# SPDX-License-Identifier: Apache-2.0
"""Unit tests for scripts/generate_distro_exposure_profiles.py.

Intent: the generator turns distribution package files into the exposure facts
used in security assessments (active modules, network listeners, run user,
AppArmor profile).  These tests pin the configuration analysis on shapes that
real distributions ship (legacy sysklogd selectors, RainerScript objects,
includes, privilege drop), the version ordering used to pick the newest
package across release/updates/security suites, deb payload reading, and the
container image profiles read from packaging/docker/rsyslog.  The oracle is the
expected set of modules, actions and privilege class for each fixture; no
network access is needed.
"""

import io
import shutil
import subprocess
import sys
import tarfile
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "scripts"))

import generate_distro_exposure_profiles as gen  # noqa: E402


UBUNTU_MAIN = """\
# /etc/rsyslog.conf (Ubuntu style)
module(load="imuxsock") # provides support for local system logging
#module(load="immark")  # provides --MARK-- message capability

# provides UDP syslog reception
#module(load="imudp")
#input(type="imudp" port="514")

module(load="imklog" permitnonkernelfacility="on")
$RepeatedMsgReduction on
$FileOwner syslog
$PrivDropToUser syslog
$PrivDropToGroup syslog
$IncludeConfig /etc/rsyslog.d/*.conf
"""

UBUNTU_DEFAULT = """\
auth,authpriv.*			/var/log/auth.log
*.*;auth,authpriv.none		-/var/log/syslog
kern.*				-/var/log/kern.log
mail.err			/var/log/mail.err
*.emerg				:omusrmsg:*
"""

FEDORA = """\
#### MODULES ####
module(load="imuxsock"    # provides support for local system logging (e.g. via logger command)
       SysSock.Use="off") # Turn off message reception via local log socket;
module(load="imjournal"             # provides access to the systemd journal
       UsePid="system" # PID nummber is retrieved as the ID of the process the journal entry originates from
       FileCreateMode="0644" # Set the access permissions for the state file
       StateFile="imjournal.state") # File to store the position in the journal
/* commented out:
module(load="imtcp")
input(type="imtcp" port="514")
*/
include(file="/etc/rsyslog.d/*.conf" mode="optional")
*.info;mail.none;authpriv.none;cron.none                /var/log/messages
authpriv.*                                              /var/log/secure
mail.*                                                  -/var/log/maillog
*.emerg                                                 :omusrmsg:*
uucp,news.crit                                          /var/log/spooler
local7.*                                                /var/log/boot.log
"""

DEBIAN_LEGACY = """\
$ModLoad imuxsock.so
$ModLoad imklog
$ModLoad imudp
$UDPServerRun 514
*.=debug;\\
\tauth,authpriv.none;\\
\tmail.none\t\t-/var/log/debug
*.emerg   *
:msg, contains, "secret"  /var/log/secret.log
& stop
if $programname == 'sshd' then /var/log/sshd.log
if $programname == 'x' then {
   action(type="omfwd" target="10.0.0.1" port="514" protocol="tcp")
}
"""


class ConfigAnalysisTest(unittest.TestCase):
    def test_ubuntu_privdrop_and_includes(self):
        files = {"/etc/rsyslog.conf": UBUNTU_MAIN, "/etc/rsyslog.d/50-default.conf": UBUNTU_DEFAULT}
        cfg = gen.analyze_config(files)
        self.assertEqual(cfg["config_files"], ["/etc/rsyslog.conf", "/etc/rsyslog.d/50-default.conf"])
        self.assertEqual(cfg["modules_loaded"], ["imklog", "imuxsock"])
        self.assertEqual(cfg["action_modules"], ["omfile", "omusrmsg"])
        self.assertEqual(cfg["modules_active"], ["imklog", "imuxsock", "omfile", "omusrmsg"])
        self.assertEqual(cfg["network_listeners"], [])
        self.assertEqual(gen.privileges(cfg, None)["class"], "privdrop")
        self.assertEqual(gen.privileges(cfg, None)["user"], "syslog")

    def test_fedora_rainerscript_and_block_comment(self):
        cfg = gen.analyze_config({"/etc/rsyslog.conf": FEDORA})
        self.assertEqual(cfg["modules_loaded"], ["imjournal", "imuxsock"])
        self.assertIn("omusrmsg", cfg["action_modules"])
        self.assertNotIn("imtcp", cfg["modules_active"])
        self.assertEqual(cfg["inputs"], [])
        self.assertEqual(cfg["unresolved_includes"], ["/etc/rsyslog.d/*.conf"])
        self.assertEqual(gen.privileges(cfg, None)["class"], "root")

    def test_legacy_directives_listeners_and_then(self):
        cfg = gen.analyze_config({"/etc/rsyslog.conf": DEBIAN_LEGACY})
        self.assertEqual(cfg["modules_loaded"], ["imklog", "imudp", "imuxsock"])
        self.assertEqual([(i["module"], i["port"]) for i in cfg["network_listeners"]], [("imudp", "514")])
        self.assertEqual(cfg["action_modules"], ["omfile", "omfwd", "omusrmsg"])
        origins = [a["origin"] for a in cfg["actions"]]
        self.assertTrue(any(o.startswith("then /var/log/sshd.log") for o in origins))
        self.assertTrue(any("action(type=omfwd)" == o for o in origins))
        # "& stop" and the debug continuation are not misread as extra actions.
        self.assertEqual(sum(1 for a in cfg["actions"] if a["module"] == "omfile"), 3)

    def test_legacy_action_mapping(self):
        cases = {"/var/log/x": "omfile", "-/var/log/x": "omfile", "?DynFile": "omfile", "@@host:514": "omfwd",
                 "|/dev/xconsole": "ompipe", ":omusrmsg:*": "omusrmsg", "*": "omusrmsg",
                 "root,admin": "omusrmsg", "~": None, "stop": None, ":ommysql:db,host": "ommysql"}
        for action, module in cases.items():
            self.assertEqual(gen.legacy_action_module(action), module, action)

    def test_comment_stripping_keeps_strings(self):
        text = 'template(name="t" type="string" string="#%msg%") # tail\n/* x */a'
        self.assertEqual(gen.strip_comments(text), 'template(name="t" type="string" string="#%msg%") \na')

    def test_systemd_and_apparmor(self):
        files = {
            "/usr/lib/systemd/system/rsyslog.service":
                "[Unit]\nDescription=x\n[Service]\nType=notify\nExecStart=/usr/sbin/rsyslogd -n\n"
                "ProtectSystem=full\nUser=syslog\n",
            "/etc/apparmor.d/usr.sbin.rsyslogd": "profile rsyslogd /usr/sbin/rsyslogd flags=(complain) {\n}\n",
        }
        sd = gen.analyze_systemd(files)
        self.assertEqual(sd["directives"], {"Type": "notify", "ExecStart": "/usr/sbin/rsyslogd -n",
                                            "ProtectSystem": "full", "User": "syslog"})
        aa = gen.analyze_apparmor(files, {"postinst": "x\naa-complain /etc/apparmor.d/usr.sbin.rsyslogd\n"})
        self.assertEqual(aa["mode_in_profile"], "complain")
        self.assertEqual(len(aa["postinst_apparmor_lines"]), 1)
        self.assertEqual(gen.privileges({}, sd)["class"], "privdrop")


class MaintainerCopyTest(unittest.TestCase):
    def test_ubuntu_default_conf_from_postinst(self):
        files = {"/etc/rsyslog.conf": UBUNTU_MAIN, "/usr/share/rsyslog/50-default.conf": UBUNTU_DEFAULT}
        control = {"postinst": "ucf --three-way /usr/share/rsyslog/50-default.conf /etc/rsyslog.d/50-default.conf\n"}
        prof = gen.build_profile(files, [], control)
        self.assertIn("omusrmsg", prof["config"]["action_modules"])
        self.assertEqual(prof["config"]["installed_by_maintainer_script"],
                         ["/usr/share/rsyslog/50-default.conf -> /etc/rsyslog.d/50-default.conf"])
        # Without a postinst reference the shared copy is not treated as installed.
        self.assertNotIn("omusrmsg", gen.build_profile(files, [], {})["config"]["action_modules"])


class VersionCompareTest(unittest.TestCase):
    def test_debian(self):
        self.assertGreater(gen.debvercmp("8.2312.0-3ubuntu9.1", "8.2312.0-3ubuntu9"), 0)
        self.assertLess(gen.debvercmp("8.2512.0~rc1-1", "8.2512.0-1"), 0)
        self.assertGreater(gen.debvercmp("1:8.0-1", "8.9-1"), 0)
        self.assertEqual(gen.debvercmp("8.2302.0-1", "8.2302.0-1"), 0)

    def test_rpm(self):
        self.assertGreater(gen.evr_cmp(("0", "8.2310.0", "4.el9_4.1"), ("0", "8.2310.0", "4.el9")), 0)
        self.assertLess(gen.rpmvercmp("1.0~rc1", "1.0"), 0)
        self.assertGreater(gen.rpmvercmp("1.0^git1", "1.0"), 0)
        self.assertGreater(gen.rpmvercmp("8.10", "8.9"), 0)


@unittest.skipUnless(shutil.which("dpkg-deb"), "dpkg-deb not installed")
class DebPayloadTest(unittest.TestCase):
    def test_reads_config_unit_and_module_list(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / "pkg"
            (root / "DEBIAN").mkdir(parents=True)
            (root / "DEBIAN" / "control").write_text(
                "Package: rsyslog\nVersion: 8.1-1\nArchitecture: amd64\nMaintainer: x <x@example.org>\n"
                "Description: test\n")
            (root / "DEBIAN" / "postinst").write_text("#!/bin/sh\napparmor_parser -r -W x || true\n")
            (root / "DEBIAN" / "postinst").chmod(0o755)
            for rel, text in {"etc/rsyslog.conf": UBUNTU_MAIN, "etc/rsyslog.d/50-default.conf": UBUNTU_DEFAULT,
                              "usr/lib/systemd/system/rsyslog.service": "[Service]\nType=notify\n",
                              "etc/apparmor.d/usr.sbin.rsyslogd": "profile rsyslogd {\n}\n",
                              "usr/lib/x86_64-linux-gnu/rsyslog/imklog.so": "",
                              "usr/share/doc/rsyslog/README": "x"}.items():
                (root / rel).parent.mkdir(parents=True, exist_ok=True)
                (root / rel).write_text(text)
            deb = Path(tmp) / "r.deb"
            subprocess.run(["dpkg-deb", "-Zxz", "--root-owner-group", "-b", str(root), str(deb)],
                           check=True, stdout=subprocess.DEVNULL)
            files, names, control = gen.payload_deb(deb.read_bytes())
        self.assertIn("/etc/rsyslog.d/50-default.conf", files)
        self.assertNotIn("/usr/share/doc/rsyslog/README", files)
        prof = gen.build_profile(files, names, control)
        self.assertEqual(prof["modules_shipped_in_main_package"], ["imklog"])
        self.assertEqual(prof["apparmor_profile"]["mode_in_profile"], "enforce")
        self.assertEqual(prof["privileges"]["user"], "syslog")
        target = gen.Target("ubuntu-24.04", "x", "deb", mac_default=gen.APPARMOR_UBUNTU)
        self.assertEqual(gen.secco_row(target, prof),
                         {"distro": "ubuntu-24.04", "privileges": "privdrop", "mac": "apparmor"})


class TarPayloadTest(unittest.TestCase):
    def test_apk_style_tar(self):
        buf = io.BytesIO()
        with tarfile.open(fileobj=buf, mode="w:gz") as tf:
            for name, data in ((".PKGINFO", b"pkgname = rsyslog\n"), ("etc/rsyslog.conf", FEDORA.encode()),
                               ("usr/lib/rsyslog/imuxsock.so", b"")):
                info = tarfile.TarInfo(name)
                info.size = len(data)
                tf.addfile(info, io.BytesIO(data))
        files, names = gen._tar_from_bytes(buf.getvalue())
        self.assertEqual(list(files), ["/etc/rsyslog.conf"])
        self.assertIn("usr/lib/rsyslog/imuxsock.so", names)


class DockerProfileTest(unittest.TestCase):
    def test_variants_from_source_tree(self):
        variants = gen.docker_profiles(REPO)
        self.assertIn("minimal", variants)
        self.assertIn("omstdout", variants["minimal"]["config"]["modules_active"])
        self.assertEqual(variants["minimal"]["final_user"], "syslog")
        for name, prof in variants.items():
            self.assertNotIn("omusrmsg", prof["config"]["action_modules"], name)
        # collector: ENV defaults enable UDP and TCP 514; TLS (6514) and RELP are off.
        listeners = sorted((i["module"], i["port"]) for i in variants["collector"]["config"]["network_listeners"])
        self.assertEqual(listeners, [("imtcp", "514"), ("imudp", "514")])
        self.assertNotIn("imrelp", variants["collector"]["config"]["modules_active"])
        self.assertEqual(variants["imbeats"]["config"]["network_listeners"][0]["port"], "5044")

    def test_config_enabled(self):
        conf = ('module(load="imudp" config.enabled=`echo $U`)\n'
                'input(type="imudp" port="514" config.enabled=`echo $U`)\n'
                'input(type="imtcp" port="10514" config.enabled="off")\n')
        files = {"/etc/rsyslog.conf": conf}
        self.assertEqual(gen.analyze_config(files, env={"U": "off"})["modules_active"], [])
        cfg = gen.analyze_config(files)
        self.assertEqual(cfg["modules_active"], ["imudp"])
        self.assertEqual(len(cfg["conditional"]), 2)
        self.assertEqual(cfg["disabled"], ["input(imtcp port=10514)"])


class TargetTableTest(unittest.TestCase):
    def test_keys_are_valid_assessment_distro_keys(self):
        # Same pattern and row limit as the per-case distro rows of security assessments.
        import re
        keys = [t.key for t in gen.TARGETS]
        self.assertEqual(len(keys), len(set(keys)))
        self.assertLessEqual(len(keys), 20)
        for key in keys:
            self.assertRegex(key, re.compile(r"^[a-z0-9][a-z0-9.+_-]{1,39}$"))
        for t in gen.TARGETS:
            self.assertTrue(all(u.startswith("https://") for u in t.urls), t.key)


if __name__ == "__main__":
    unittest.main()
