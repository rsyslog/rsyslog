#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Intent: with the gtls driver and PermitExpiredCerts="on", only the expiry
# of a certificate may be tolerated. A certificate that is expired AND has
# another defect must still be refused. GnuTLS stops checking a chain at the
# first expired certificate (it then checks neither the signatures above it
# nor the CRL), so the driver must verify such chains again without time
# checks before it accepts them.
#
# Setup: imtcp, gtls, x509/certvalid, PermitExpiredCerts="on"; listener A
# without CRL, listener B with a CRL (generated here) that revokes the
# expired client certificate.
# 1. control (A): an expired client certificate issued by the trusted CA is
#    accepted (msgnum:00000000 is stored).
# 2. attack (A): same key, also expired, but self-signed: refused.
# 3. attack (A): a fresh leaf signed with the expired (non-CA) client
#    certificate, sent with it as chain: refused.
# 4. attack (B): the expired client certificate, which the CRL revokes:
#    refused.
# Oracle: the output contains exactly msgnum 0; msgnums 1-3 are never
# stored. Each refused connection logs "not permitted to talk to peer".
# rsyslogd's own messages go to a separate omfile; the test waits for three
# such lines there and fails if they do not appear.
# yaml-imtcp-tls-gtls-permitexpired-unknown-ca.sh runs the same scenario with
# the listeners configured in YAML (USE_YAML=yes).
# added 2026-12-13 by rgerhards
. ${srcdir:=.}/diag.sh init
command -v openssl >/dev/null || skip_test "openssl CLI missing"
X="$srcdir/testsuites/x.509"
W="$RSYSLOG_DYNNAME.g1"
DIAGLOG="$RSYSLOG_DYNNAME.internal.log"
mkdir -p "$W"
# self-signed and expired. "openssl ca" takes fixed dates also with the old
# OpenSSL of CentOS 7, which lacks "openssl x509 -preserve_dates".
: > "$W/self.txt"
echo 4242 > "$W/self.serial"
cat > "$W/self.cnf" <<EOC
[ca]
default_ca = self
[self]
database = $W/self.txt
serial = $W/self.serial
new_certs_dir = $W
default_md = sha256
policy = any
[any]
commonName = supplied
EOC
openssl req -new -key "$X/client-expired-key.pem" -subj "/CN=selfsigned.example" -out "$W/self.csr" \
	2>/dev/null || error_exit 1
openssl ca -config "$W/self.cnf" -batch -notext -selfsign -keyfile "$X/client-expired-key.pem" -in "$W/self.csr" \
	-startdate 181211000000Z -enddate 181212000000Z -out "$W/selfsigned-expired.pem" 2>/dev/null || error_exit 1
# leaf "issued" by the expired end-entity certificate (CA:FALSE)
openssl req -new -newkey rsa:2048 -nodes -keyout "$W/forged-key.pem" -subj "/CN=forged.example" \
	-out "$W/forged.csr" 2>/dev/null || error_exit 1
openssl x509 -req -in "$W/forged.csr" -CA "$X/client-expired-cert.pem" -CAkey "$X/client-expired-key.pem" \
	-set_serial 4243 -days 30 -out "$W/forged-leaf.pem" 2>/dev/null || error_exit 1
cat "$W/forged-leaf.pem" "$X/client-expired-cert.pem" > "$W/forged-chain.pem"
# CRL of the test CA that revokes the expired client certificate
serial=$(openssl x509 -in "$X/client-expired-cert.pem" -noout -serial | cut -d= -f2)
subject=$(openssl x509 -in "$X/client-expired-cert.pem" -noout -subject -nameopt compat | sed 's/^subject=//')
printf 'R\t181213152523Z\t181213000000Z\t%s\tunknown\t%s\n' "$serial" "$subject" > "$W/index.txt"
echo 01 > "$W/crlnumber"
printf '[ ca ]\ndefault_ca = rstb\n[ rstb ]\ndatabase = %s\ncrlnumber = %s\ndefault_md = sha256\ndefault_crl_days = 30\n' \
	"$W/index.txt" "$W/crlnumber" > "$W/ca.cnf"
openssl ca -config "$W/ca.cnf" -gencrl -keyfile "$X/ca-key.pem" -cert "$X/ca.pem" -out "$W/crl.pem" \
	2>/dev/null || error_exit 1

generate_conf
add_conf '
global(	processInternalMessages="on"
	defaultNetstreamDriverCAFile="'$X/ca.pem'"
	defaultNetstreamDriverCertFile="'$X/client-cert.pem'"
	defaultNetstreamDriverKeyFile="'$X/client-key.pem'")
'
if [ "${USE_YAML:-no}" = "yes" ]; then
	add_conf '
include(file="'${TESTCONF_NM}'.yaml")
'
	add_yaml_conf 'modules:'
	add_yaml_conf '  - load: "../plugins/imtcp/.libs/imtcp"'
	add_yaml_conf '    streamDriver.name: "gtls"'
	add_yaml_conf '    streamDriver.mode: "1"'
	add_yaml_conf '    streamDriver.authMode: "x509/certvalid"'
	add_yaml_conf '    streamDriver.permitExpiredCerts: "on"'
	add_yaml_conf ''
	add_yaml_conf 'inputs:'
	add_yaml_conf '  - type: imtcp'
	add_yaml_conf '    address: "127.0.0.1"'
	add_yaml_conf '    port: "0"'
	add_yaml_conf "    listenPortFileName: \"${RSYSLOG_DYNNAME}.tcpflood_port\""
	add_yaml_conf '  - type: imtcp'
	add_yaml_conf '    address: "127.0.0.1"'
	add_yaml_conf '    port: "0"'
	add_yaml_conf "    listenPortFileName: \"${RSYSLOG_DYNNAME}.crl_port\""
	add_yaml_conf "    streamDriver.CRLFile: \"$W/crl.pem\""
else
	add_conf '
module(	load="../plugins/imtcp/.libs/imtcp"
	StreamDriver.Name="gtls"
	StreamDriver.Mode="1"
	StreamDriver.AuthMode="x509/certvalid"
	StreamDriver.PermitExpiredCerts="on")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.crl_port"
	streamDriver.CRLFile="'$W/crl.pem'")
'
fi
add_conf '
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
:msg, contains, "msgnum:" action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
:syslogtag, contains, "rsyslogd" action(type="omfile" file="'$DIAGLOG'")
'
startup
# startup finds the port file only in a RainerScript config
assign_tcpflood_port "$RSYSLOG_DYNNAME.tcpflood_port"
assign_file_content CRL_PORT "$RSYSLOG_DYNNAME.crl_port"
# 1. control: CA-issued but expired
tcpflood -p$TCPFLOOD_PORT -m1 -i0 -Ttls -x"$X/ca.pem" -Z"$X/client-expired-cert.pem" -z"$X/client-expired-key.pem"
# 2-4: the server may close the connection while tcpflood still writes, so its
# exit status is no oracle (--check-only); the refusals are counted below.
# 2. self-signed and expired
tcpflood --check-only -p$TCPFLOOD_PORT -m1 -i1 -Ttls -x"$X/ca.pem" -Z"$W/selfsigned-expired.pem" \
	-z"$X/client-expired-key.pem" >/dev/null 2>&1
# 3. forged leaf below the expired end-entity certificate
tcpflood --check-only -p$TCPFLOOD_PORT -m1 -i2 -Ttls -x"$X/ca.pem" -Z"$W/forged-chain.pem" \
	-z"$W/forged-key.pem" >/dev/null 2>&1
# 4. expired and revoked
tcpflood --check-only -p$CRL_PORT -m1 -i3 -Ttls -x"$X/ca.pem" -Z"$X/client-expired-cert.pem" \
	-z"$X/client-expired-key.pem" >/dev/null 2>&1
wait_file_lines "$RSYSLOG_OUT_LOG" 1
# wait (bounded) until all three refusals are logged
refused=0
for _ in $(seq 1 100); do
	[ -f "$DIAGLOG" ] && refused=$(grep -c "not permitted to talk to peer" "$DIAGLOG")
	[ "$refused" -ge 3 ] && break
	$TESTTOOL_DIR/msleep 100
done
if [ "$refused" -lt 3 ]; then
	echo "FAIL: only $refused of 3 defective certificates were refused"
	cat "$DIAGLOG"
	error_exit 1
fi
shutdown_when_empty
wait_shutdown
if grep -qE "0000000[123]" "$RSYSLOG_OUT_LOG"; then
	echo "FAIL: a defective expired certificate was accepted with PermitExpiredCerts=on"
	cat "$RSYSLOG_OUT_LOG"
	error_exit 1
fi
content_check "00000000"
content_check "signer not found" "$DIAGLOG"
exit_test
