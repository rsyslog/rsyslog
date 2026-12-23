#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Apply the daily-stable feature and package-profile contract."""

import argparse
import fnmatch
import json
import pathlib
import re
import sys


def fail(message):
    raise SystemExit(message)


def replace_once(text, pattern, replacement, label):
    matches = list(re.finditer(pattern, text))
    if len(matches) != 1:
        fail(f"could not find unique {label}")
    return re.sub(pattern, replacement, text, count=1)


def load_contract(path):
    contract = json.loads(pathlib.Path(path).read_text(encoding="utf-8"))
    yaml_feature = contract.get("yaml", {})
    if yaml_feature.get("required_in_base") is not True:
        fail("feature contract must require YAML support in the base package")

    modules = contract.get("module_packages", [])
    module_names = {module.get("module") for module in modules}
    required_modules = {"openssl", "gnutls", "omhttp", "omotel"}
    if not required_modules.issubset(module_names):
        fail("feature contract must define openssl, gnutls, omhttp, and omotel module packages")
    if len(module_names) != len(modules):
        fail("feature contract contains duplicate module names")

    bundles = contract.get("bundles", [])
    bundle_names = {bundle.get("bundle") for bundle in bundles}
    if len(bundle_names) != len(bundles):
        fail("feature contract contains duplicate bundle names")
    bundles_by_name = {bundle["bundle"]: bundle for bundle in bundles}
    for module in modules:
        bundle = module.get("bundle")
        if bundle is None:
            continue
        if bundle not in bundles_by_name:
            fail(f"module {module['module']} names unknown bundle {bundle}")
        # A bundle is a Debian/Ubuntu and RPM construct.  Alpine packages one
        # plugin per subpackage natively, so a bundled module must not apply
        # there without its own package name.
        if "apk" in module.get("families", ("deb", "rpm", "apk")) and "apk" not in module.get(
                "package_names", {}):
            fail(f"bundled module {module['module']} needs its own apk package name or families without apk")
        module["_bundle"] = bundles_by_name[bundle]

    profiles = contract.get("profiles", [])
    profile_names = {profile.get("profile") for profile in profiles}
    if profile_names != {"standard", "full"}:
        fail("feature contract must define standard and full profiles")
    if len(profile_names) != len(profiles):
        fail("feature contract contains duplicate profile names")
    for profile in profiles:
        listed = set(profile.get("modules", []))
        for additional in profile.get("additional_modules", {}).values():
            listed |= set(additional)
        unknown = listed - module_names
        if unknown:
            fail(f"profile {profile['profile']} contains unknown modules: {sorted(unknown)}")
    return yaml_feature, modules, profiles


def package_name_for(module, flavor):
    """Return the package that carries a module for a package-name flavor.

    A module with a ``bundle`` shares that bundle's package on Debian, Ubuntu
    and RPM targets.  Alpine keeps its native one-package-per-plugin layout.
    """
    bundle = module.get("_bundle")
    if bundle is not None and flavor != "apk":
        return bundle["package_names"][flavor]
    return module["package_names"][flavor]


def package_text_for(module):
    """Return (summary, description) of the package that carries a module."""
    source = module.get("_bundle") or module
    return source["summary"], source["description"]


def legacy_names_for(modules, family):
    names = []
    for module in modules:
        for name in module.get("legacy_package_names", {}).get(family, []):
            if name not in names:
                names.append(name)
    return names


def require_dependency(declarations, dependency, source_name, what="YAML"):
    dependency_pattern = rf"(?<![A-Za-z0-9_.+-]){re.escape(dependency)}(?![A-Za-z0-9_.+-])"
    if not re.search(dependency_pattern, "\n".join(declarations)):
        fail(f"{source_name} does not declare required {what} dependency {dependency}")


def modules_for(modules, family):
    """Return the module packages that apply to a package family.

    A module entry may list ``families`` (deb, rpm, apk) to limit where it is
    added; without it the entry applies everywhere.  Limiting keeps an
    add-on for one family from changing the packaging of targets where it
    was never validated.
    """
    return [module for module in modules if family in module.get("families", (family,))]


def has_dependency(declarations, dependency):
    dependency_pattern = rf"(?<![A-Za-z0-9_.+-]){re.escape(dependency)}(?![A-Za-z0-9_.+-])"
    return bool(re.search(dependency_pattern, "\n".join(declarations)))


def module_build_dependency_available(module, family, declarations, source_name):
    """Check a module's build dependency against the baseline's declarations.

    ``build_dependencies`` names one package, or a list of alternative
    spellings of which one must be declared.  A missing dependency fails the
    overlay, unless the entry is marked ``optional_build_dependency``: such a
    module is offered only on targets whose policy declares the library, so
    a distribution that does not ship it simply gets no package.
    """
    dependency = module.get("build_dependencies", {}).get(family)
    if not dependency:
        return True
    alternatives = [dependency] if isinstance(dependency, str) else list(dependency)
    if any(has_dependency(declarations, alternative) for alternative in alternatives):
        return True
    if module.get("optional_build_dependency") is True:
        return False
    require_dependency(declarations, alternatives[0], source_name, module["module"])
    return True


def debian_build_dependencies(control):
    source_stanza = re.split(r"\n\s*\n", control, maxsplit=1)[0]
    lines = source_stanza.splitlines()
    declarations = []
    for index, line in enumerate(lines):
        match = re.match(r"^Build-Depends:\s*(.*)$", line)
        if not match:
            continue
        declarations.append(match.group(1))
        for continuation in lines[index + 1:]:
            if not continuation.startswith((" ", "\t")):
                break
            declarations.append(continuation.strip())
    return declarations


def rpm_build_dependencies(spec):
    return re.findall(r"(?m)^BuildRequires:\s*(.*)$", spec)


def alpine_build_dependencies(apkbuild):
    match = re.search(
        r"(?ms)^makedepends=(?P<quote>['\"])(?P<value>.*?)(?P=quote)\s*$",
        apkbuild,
    )
    if not match:
        fail("could not find Alpine makedepends assignment")
    return [match.group("value")]


def add_configure_flag(text, configure_flag, pattern, label, indentation=None):
    if configure_flag in text:
        return text
    # A native baseline may switch the option off explicitly.  The last
    # spelling wins in autoconf, so drop that line instead of racing it.
    disable_flag = configure_flag.replace("--enable-", "--disable-", 1)
    text = re.sub(rf"(?m)^[ \t]*{re.escape(disable_flag)}[ \t]*\\\n", "", text)
    if re.search(rf"(?<![A-Za-z0-9_-]){re.escape(disable_flag)}(?![A-Za-z0-9_-])", text):
        fail(f"baseline disables {configure_flag[2:]} in a form the overlay cannot remove")
    matches = list(re.finditer(pattern, text))
    if len(matches) != 1:
        fail(f"could not find unique {label}")
    match = matches[0]
    if indentation is None:
        indentation = match.group(1)
    addition = f"{indentation}{configure_flag} \\\n"
    return text[:match.start()] + addition + text[match.start():]


def debian_module_stanza(package_name, summary, description, legacy_names):
    relations = ""
    if legacy_names:
        # The former one-module packages stay installable by name, and a
        # real package of that name cannot stay beside its replacement.
        provided = ",\n          ".join(f"{name} (= ${{binary:Version}})" for name in legacy_names)
        plain = ",\n           ".join(legacy_names)
        relations = (
            f"Provides: {provided}\n"
            f"Conflicts: {plain}\n"
            f"Replaces: {plain}\n"
        )
    return (
        f"\nPackage: {package_name}\n"
        "Architecture: any\n"
        "Depends: ${shlibs:Depends},\n"
        "         ${misc:Depends},\n"
        "         rsyslog (= ${binary:Version})\n"
        f"{relations}"
        f"Description: {summary}\n"
        f" {description}\n"
    )


def debian_profile_stanza(profile, dependency_packages, suggested_packages):
    dependencies = ["${misc:Depends}", "rsyslog (= ${binary:Version})"]
    dependencies.extend(f"{name} (= ${{binary:Version}})" for name in dependency_packages)
    formatted_dependencies = ",\n         ".join(dependencies)
    suggests = ""
    if suggested_packages:
        suggests = "Suggests: " + ",\n          ".join(suggested_packages) + "\n"
    return (
        f"\nPackage: {profile['package_names']['deb']}\n"
        "Architecture: all\n"
        f"Depends: {formatted_dependencies}\n"
        f"{suggests}"
        f"Description: {profile['summary']}\n"
        " This package installs a version-locked rsyslog functionality profile.\n"
        " The modules it covers are listed below /usr/share/rsyslog/profiles.\n"
    )


def normalize_debian_install_path(path):
    """Normalize Debian multiarch spellings used in baseline install manifests.

    The legacy PPA manifests also name their files below debian/tmp/, which
    dh_install treats like the plain path.
    """
    path = path.replace("${DEB_HOST_MULTIARCH}", "*")
    return path.removeprefix("debian/tmp/")


def debian_manifest_entries(manifest):
    """Return the normalized source paths of one dh_install manifest."""
    entries = set()
    for line in manifest.read_text(encoding="utf-8").splitlines():
        fields = line.split()
        # dh-exec manifests may start with an architecture filter.
        fields = [field for field in fields if not (field.startswith("[") and field.endswith("]"))]
        if fields and not fields[0].startswith("#"):
            entries.add(normalize_debian_install_path(fields[0]))
    return entries


def debian_package_names(control):
    return re.findall(r"(?m)^Package:\s*(\S+)\s*$", control)


def apply_debian(packaging_dir, contract_path):
    root = pathlib.Path(packaging_dir)
    yaml_feature, modules, profiles = load_contract(contract_path)
    control_path = root / "control"
    rules_path = root / "rules"
    if not control_path.is_file() or not rules_path.is_file():
        fail(f"missing Debian control or rules file below {root}")

    control = control_path.read_text(encoding="utf-8")
    rules = rules_path.read_text(encoding="utf-8")
    build_dependencies = debian_build_dependencies(control)
    require_dependency(
        build_dependencies,
        yaml_feature["build_dependencies"]["deb"],
        "Debian Build-Depends",
    )
    if "--disable-libyaml" in rules:
        fail("Debian rules explicitly disable required YAML support")

    # Native packaging installs modules below the multiarch libdir.  The
    # legacy Adiscon PPA layout, kept for existing Ubuntu releases, configures
    # --libdir=/usr/lib and installs them in usr/lib/rsyslog.
    if re.search(r"--libdir=/usr/lib(\s|\\|$)", rules):
        module_dir = "usr/lib/rsyslog"
    else:
        module_dir = "usr/lib/${DEB_HOST_MULTIARCH}/rsyslog"
    # A baseline that still declares the former one-module packages is the
    # legacy layout: its users keep that split, so no bundle is built there.
    legacy_names = {
        name for module in modules for name in module.get("legacy_package_names", {}).get("deb", [])
    }
    legacy_layout = bool(legacy_names & set(debian_package_names(control)))

    def module_path(module_file):
        return f"{module_dir}/{module_file}"

    def native_owner(module_file, own_manifest=None):
        """Return (package, by_wildcard) of the manifest that ships a module."""
        normalized = normalize_debian_install_path(module_path(module_file))
        wildcard_owner = None
        for other in sorted(root.glob("*.install")):
            if other == own_manifest:
                continue
            entries = debian_manifest_entries(other)
            if normalized in entries:
                return other.name.removesuffix(".install"), False
            name_patterns = [entry for entry in entries if any(c in entry.rsplit("/", 1)[-1] for c in "*?[")]
            if any(fnmatch.fnmatchcase(normalized, pattern) for pattern in name_patterns):
                wildcard_owner = other.name.removesuffix(".install")
        return wildcard_owner, wildcard_owner is not None

    # module name -> package that ships it on this target
    shipped_by = {}
    # add-on package -> modules the overlay puts into it, in contract order
    added = {}
    for module in modules_for(modules, "deb"):
        package_name = package_name_for(module, "deb")
        own_manifest = root / f"{package_name}.install"
        # A module the native packaging already ships in another package
        # (for example Debian's rsyslog package) stays where it is.
        owner, by_wildcard = native_owner(module["module_file"], own_manifest)
        if owner and by_wildcard and module["configure_flag"] not in rules:
            # A wildcard such as pm*.so in a native manifest would pick the
            # module up once it is built.  That would change what the native
            # package contains, so the module is not built on this target.
            print(f"{module['module']}: {owner}.install would take it by wildcard, not built")
            continue
        if owner:
            print(f"{module['module']}: shipped natively by {owner}.install, no add-on package")
            shipped_by[module["module"]] = owner
            continue
        expected_path = module_path(module["module_file"])
        normalized_expected_path = normalize_debian_install_path(expected_path)
        if (own_manifest.exists() and package_name not in added
                and normalized_expected_path in debian_manifest_entries(own_manifest)):
            # A native package of the add-on's own name already ships it.
            rules = add_configure_flag(
                rules,
                module["configure_flag"],
                r"(?m)^(\s*)--enable-omprog\s+\\$",
                "Debian configure option anchor",
            )
            shipped_by[module["module"]] = package_name
            continue
        if module.get("_bundle") is not None and legacy_layout:
            # Existing releases keep the split their users know.
            print(f"{module['module']}: bundle {package_name} is not built in the legacy package layout")
            continue
        if not module_build_dependency_available(
                module, "deb", build_dependencies, "Debian Build-Depends"):
            print(f"{module['module']}: build dependency not declared for this target, no add-on package")
            continue

        rules = add_configure_flag(
            rules,
            module["configure_flag"],
            r"(?m)^(\s*)--enable-omprog\s+\\$",
            "Debian configure option anchor",
        )

        if own_manifest.exists() and package_name not in added:
            # A native package of this name must already own the module.
            fail(f"existing {own_manifest.name} does not own {expected_path}")
        elif own_manifest.exists():
            if normalized_expected_path not in debian_manifest_entries(own_manifest):
                with own_manifest.open("a", encoding="utf-8") as manifest:
                    manifest.write(expected_path + "\n")
        else:
            own_manifest.write_text(expected_path + "\n", encoding="utf-8")
        added.setdefault(package_name, []).append(module)
        shipped_by[module["module"]] = package_name

    existing_packages = set(debian_package_names(control))
    for package_name, package_modules in added.items():
        if package_name in existing_packages:
            continue
        summary, description = package_text_for(package_modules[0])
        control = control.rstrip() + "\n" + debian_module_stanza(
            package_name, summary, description, legacy_names_for(package_modules, "deb"))
        existing_packages.add(package_name)

    modules_by_name = {module["module"]: module for module in modules}
    profile_packages = {profile["package_names"]["deb"] for profile in profiles}
    for profile in profiles:
        package_name = profile["package_names"]["deb"]
        dependency_packages = []
        covered_files = []

        def cover(module_file, owner, what):
            if owner is None:
                # Native-layout targets carry the same profile everywhere.
                if not legacy_layout and profile.get("strict") is True:
                    fail(f"profile {profile['profile']}: {what} is not available on this target")
                print(f"profile {profile['profile']}: {what} is not available on this target, left out")
                return
            covered_files.append(module_file)
            if owner != "rsyslog" and owner not in dependency_packages:
                dependency_packages.append(owner)

        for name in profile["modules"] + profile.get("additional_modules", {}).get("deb", []):
            module = modules_by_name[name]
            if "deb" not in module.get("families", ("deb",)):
                continue
            cover(module["module_file"], shipped_by.get(name), f"module {name}")
        for module_file in profile.get("native_modules", {}).get("deb", []):
            cover(module_file, native_owner(module_file)[0], f"native module {module_file}")

        suggested_packages = []
        if "deb" in profile.get("everything", []):
            excluded = set(profile.get("exclude", {}).get("deb", []))
            suggest_only = profile.get("suggest_only", {}).get("deb", [])
            for other in debian_package_names(control):
                if (not other.startswith("rsyslog-") or other in profile_packages
                        or other in excluded or other.endswith("-dbgsym")):
                    continue
                if other in suggest_only:
                    suggested_packages.append(other)
                elif other not in dependency_packages:
                    dependency_packages.append(other)
            for name, owner in shipped_by.items():
                module_file = modules_by_name[name]["module_file"]
                if module_file not in covered_files and owner not in suggest_only:
                    covered_files.append(module_file)

        if package_name not in existing_packages:
            control = control.rstrip() + "\n" + debian_profile_stanza(
                profile, dependency_packages, suggested_packages)
            existing_packages.add(package_name)
        # The profile package states which modules it covers, so the
        # published-package smoke test checks exactly what was built.
        # A module that cannot pass a bare load in a config check (it needs
        # mandatory parameters) is marked "load_test": false and not listed.
        not_loadable = {module["module_file"] for module in modules if module.get("load_test") is False}
        list_name = f"{package_name}.modules"
        (root / list_name).write_text(
            "".join(
                f"{module_file.removesuffix('.so')}\n"
                for module_file in covered_files
                if module_file not in not_loadable
            ),
            encoding="utf-8",
        )
        (root / f"{package_name}.install").write_text(
            f"debian/{list_name} usr/share/rsyslog/profiles/\n", encoding="utf-8")

    control_path.write_text(control, encoding="utf-8")
    rules_path.write_text(rules, encoding="utf-8")


def rpm_exact_requirement(package_name, flavor):
    if flavor == "opensuse":
        return f"{package_name} = %{{version}}-%{{release}}"
    return f"{package_name} = %version-%release"


def rpm_module_block(module, flavor):
    package_name = module["package_names"][flavor]
    suffix = package_name.removeprefix("rsyslog-")
    group = "Group:          System/Daemons\n" if flavor == "opensuse" else ""
    base_name = "%{name}" if flavor == "opensuse" else "%name"
    return (
        f"%package {suffix}\n"
        f"Requires:       {rpm_exact_requirement(base_name, flavor)}\n"
        f"Summary:        {module['summary']}\n"
        f"{group}\n"
        f"%description {suffix}\n"
        f"{module['description']}\n\n"
    )


def rpm_profile_block(profile, modules_by_name, flavor):
    package_name = profile["package_names"][flavor]
    suffix = package_name.removeprefix("rsyslog-")
    requirements = [rpm_exact_requirement("%{name}" if flavor == "opensuse" else "%name", flavor)]
    requirements.extend(
        rpm_exact_requirement(modules_by_name[name]["package_names"][flavor], flavor)
        for name in profile["modules"]
        if "rpm" in modules_by_name[name].get("families", ("rpm",))
    )
    requirement_lines = "".join(f"Requires:       {requirement}\n" for requirement in requirements)
    group = "Group:          System/Daemons\n" if flavor == "opensuse" else ""
    return (
        f"%package {suffix}\n"
        "BuildArch:      noarch\n"
        f"{requirement_lines}"
        f"Summary:        {profile['summary']}\n"
        f"{group}\n"
        f"%description {suffix}\n"
        "This empty package installs a version-locked, cross-distribution rsyslog\n"
        "functionality profile.\n\n"
    )


def apply_rpm(spec_path, contract_path, flavor):
    path = pathlib.Path(spec_path)
    yaml_feature, modules, profiles = load_contract(contract_path)
    text = path.read_text(encoding="utf-8")
    require_dependency(
        rpm_build_dependencies(text),
        yaml_feature["build_dependencies"]["rpm"],
        "RPM BuildRequires",
    )
    if "--disable-libyaml" in text:
        fail("RPM spec explicitly disables required YAML support")

    for module in modules_for(modules, "rpm"):
        package_name = module["package_names"][flavor]
        suffix = package_name.removeprefix("rsyslog-")
        if not re.search(rf"(?m)^%package\s+{re.escape(suffix)}$", text):
            text = replace_once(text, r"(?m)^%prep\s*$", rpm_module_block(module, flavor) + "%prep", "RPM %prep")

        text = add_configure_flag(
            text,
            module["configure_flag"],
            r"(?m)^(\s*)--enable-omhttp\s*\\$",
            "RPM configure option anchor",
            "\t",
        )

        if flavor == "opensuse" and module["module_file"] not in text:
            text = replace_once(
                text,
                r"(?m)^(\s*omhttpfs\.so\s*\\)$",
                rf"\1\n\t\t{module['module_file']} \\",
                "openSUSE module relocation anchor",
            )

        files_header = f"%files {suffix}"
        module_macro = "%{rsyslog_module_dir_withdeps}" if flavor == "opensuse" else "%{_libdir}/rsyslog"
        if not re.search(rf"(?m)^{re.escape(files_header)}$", text):
            files = f"{files_header}\n{module_macro}/{module['module_file']}\n\n"
            text = replace_once(text, r"(?m)^%changelog\s*$", files + "%changelog", "RPM %changelog")

    modules_by_name = {module["module"]: module for module in modules}
    for profile in profiles:
        package_name = profile["package_names"][flavor]
        suffix = package_name.removeprefix("rsyslog-")
        if not re.search(rf"(?m)^%package\s+{re.escape(suffix)}$", text):
            text = replace_once(
                text,
                r"(?m)^%prep\s*$",
                rpm_profile_block(profile, modules_by_name, flavor) + "%prep",
                "RPM %prep",
            )
        files_header = f"%files {suffix}"
        if not re.search(rf"(?m)^{re.escape(files_header)}$", text):
            text = replace_once(text, r"(?m)^%changelog\s*$", files_header + "\n\n%changelog", "RPM %changelog")

    path.write_text(text, encoding="utf-8")


def alpine_profile_function(profile, modules_by_name):
    dependencies = [f"$pkgname=$pkgver-r$pkgrel"]
    dependencies.extend(
        f"{modules_by_name[name]['package_names']['apk']}=$pkgver-r$pkgrel"
        for name in profile["modules"]
        if "apk" in modules_by_name[name].get("families", ("apk",))
    )
    depends = " ".join(dependencies)
    return (
        f"\n_profile_{profile['profile']}() {{\n"
        f"\tpkgdesc=\"{profile['summary']}\"\n"
        f"\tdepends=\"{depends}\"\n"
        "\tmkdir -p \"$subpkgdir\"\n"
        "}\n"
    )


def apply_alpine(apkbuild_path, contract_path):
    path = pathlib.Path(apkbuild_path)
    yaml_feature, modules, profiles = load_contract(contract_path)
    text = path.read_text(encoding="utf-8")
    require_dependency(
        alpine_build_dependencies(text),
        yaml_feature["build_dependencies"]["apk"],
        "Alpine makedepends",
    )
    if "--disable-libyaml" in text:
        fail("APKBUILD explicitly disables required YAML support")

    plugins_match = re.search(r'(?ms)^_plugins="\n(?P<body>.*?)\n\s*"$', text)
    if not plugins_match:
        fail("could not find Alpine _plugins block")
    plugin_entries = {}
    for line in plugins_match.group("body").splitlines():
        if line.strip():
            group, *files = line.strip().split(":")
            plugin_entries[group] = files or [group]
    for module in modules_for(modules, "apk"):
        package_name = module["package_names"]["apk"]
        plugin_name = package_name.removeprefix("rsyslog-")
        native_owners = {group for group, files in plugin_entries.items() if module["module"] in files}
        if len(native_owners) > 1:
            fail(f"Alpine has multiple native package owners for {module['module']}: {sorted(native_owners)}")
        if not native_owners and plugin_name not in plugin_entries:
            text = replace_once(
                text,
                r"(?m)^(\s*omotel(?:\s*:[^\n]+)?\s*)$",
                rf"\1\n\t{plugin_name}",
                "Alpine plugin package anchor",
            )
            plugin_entries[plugin_name] = [module["module"]]

        text = add_configure_flag(
            text,
            module["configure_flag"],
            r"(?m)^(\s*)--enable-omotel\s*\\$",
            "Alpine configure option anchor",
            "\t\t",
        )

    modules_by_name = {module["module"]: module for module in modules}
    profile_subpackages = " ".join(
        f"{profile['package_names']['apk']}:_profile_{profile['profile']}" for profile in profiles
    )
    if profile_subpackages not in text:
        text = replace_once(
            text,
            r'(?m)^(subpackages="[^"]*)"$',
            rf'\1 {profile_subpackages}"',
            "Alpine subpackages assignment",
        )
    for profile in profiles:
        function_name = f"_profile_{profile['profile']}()"
        if function_name not in text:
            text = text.rstrip() + "\n" + alpine_profile_function(profile, modules_by_name)

    path.write_text(text, encoding="utf-8")


def main():
    parser = argparse.ArgumentParser()
    subparsers = parser.add_subparsers(dest="command", required=True)
    debian = subparsers.add_parser("debian")
    debian.add_argument("packaging_dir")
    debian.add_argument("contract")
    rpm = subparsers.add_parser("rpm")
    rpm.add_argument("spec")
    rpm.add_argument("contract")
    rpm.add_argument("flavor", choices=("rpm", "opensuse"))
    alpine = subparsers.add_parser("alpine")
    alpine.add_argument("apkbuild")
    alpine.add_argument("contract")
    args = parser.parse_args()

    if args.command == "debian":
        apply_debian(args.packaging_dir, args.contract)
    elif args.command == "rpm":
        apply_rpm(args.spec, args.contract, args.flavor)
    elif args.command == "alpine":
        apply_alpine(args.apkbuild, args.contract)


if __name__ == "__main__":
    try:
        main()
    except (KeyError, json.JSONDecodeError) as error:
        print(f"invalid package feature contract: {error}", file=sys.stderr)
        raise SystemExit(1) from error
