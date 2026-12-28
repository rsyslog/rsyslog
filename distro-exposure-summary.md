# rsyslog distribution exposure profiles

Generated 2026-12-28T12:40:21Z by `scripts/generate_distro_exposure_profiles.py`.
Details and caveats: `distro-exposure-profiles.json`.

| Target | rsyslog | Run as | MAC | Network listeners | Active modules |
|---|---|---|---|---|---|
| debian-12 | 8.2302.0-1+deb12u1 | root | none | none | imklog, imuxsock, omfile, omusrmsg |
| debian-13 | 8.2504.0-1+deb13u2 | root | none | none | imklog, imuxsock, omfile, omusrmsg |
| ubuntu-22.04 | 8.2112.0-2ubuntu2.8 | syslog (privdrop) | apparmor | none | imklog, imuxsock, omfile, omusrmsg |
| ubuntu-24.04 | 8.2312.0-3ubuntu9.7 | syslog (privdrop) | apparmor | none | imklog, imuxsock, omfile, omusrmsg |
| ubuntu-26.04 | 8.2512.0-1ubuntu4.5 | syslog (privdrop) | apparmor | none | imklog, imuxsock, omfile, omusrmsg |
| rhel-8 | 8.2102.0-15.el8_10.7 | root | selinux | none | imjournal, imuxsock, omfile, omusrmsg |
| rhel-9 | 8.2604.0-4.el9_9.1 | root | selinux | none | imjournal, imuxsock, omfile, omusrmsg |
| rhel-10 | 8.2604.0-5.el10_3.4 | root | selinux | none | imjournal, imuxsock, omfile, omusrmsg |
| fedora-44 | 8.2604.0-1.fc44 | root | selinux | none | imjournal, imuxsock, omfile, omusrmsg |
| fedora-45 | 8.2604.0-4.fc45 | root | selinux | none | imjournal, imuxsock, omfile, omusrmsg |
| opensuse-leap-16.0 | 8.2608.0-160000.2.1 | root | selinux | none | imklog, immark, imuxsock, omfile, omusrmsg |
| opensuse-tumbleweed | 8.2608.0-10.1 | root | selinux | none | imklog, immark, imuxsock, omfile, omusrmsg |
| alpine-3.23 | 8.2512.0-r2 | root | none | none | imklog, immark, imuxsock, omfile, omusrmsg |
| alpine-3.24 | 8.2610.0-r1 | root | none | none | imkmsg, imuxsock, omfile, omusrmsg |
| arch | not_found | | | | |
| adiscon-ppa | 8.2612.1-0adiscon1noble1 | syslog (privdrop) | apparmor | none | imklog, imuxsock, omfile, omusrmsg |
| adiscon-daily | 8.2612.27-1adiscon1 | syslog (privdrop) | apparmor | none | imklog, imuxsock, omfile, omusrmsg |
| adiscon-rpm | 8.2612.1-1.el9 | root | selinux | none | imjournal, imuxsock, omfile, omusrmsg |
| docker/minimal | from source | syslog | runtime | none | omstdout |
| docker/standard | from source | syslog | runtime | none | omstdout |
| docker/collector | from source | root | runtime | imudp:514, imtcp:514 | imtcp, imudp, omfile, omstdout |
| docker/dockerlogs | from source | root | runtime | none | imdocker, omfwd, omstdout |
| docker/etl | from source | root | runtime | imudp:514, imtcp:514, imrelp:2514 | imrelp, imtcp, imudp, omhttp, omstdout |
| docker/imbeats | from source | syslog | runtime | imbeats:5044 | imbeats, omfile, omstdout |
