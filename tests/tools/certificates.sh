#!/usr/bin/env bash
# The certificates of the tests of the encrypted links (Zenoh, REST): two authorities, and the certificates they sign.
# Made for a run and valid two days, never committed.
#
# Usage: tests/tools/certificates.sh <folder>
#   writes in the folder (created if missing), each <name>.crt beside its <name>.key:
#   ca         the authority of the system, which signs member, elsewhere and expired
#   member     a program of the system, for 127.0.0.1 and localhost
#   elsewhere  another one, whose certificate names a host that is not this machine
#   expired    one whose certificate is over
#   other-ca   an authority the system does not know, which signs stranger
#   stranger   a program that must not come in
set -euo pipefail

if [ $# -ne 1 ] || [ "$1" = -h ] || [ "$1" = --help ]; then
	sed -n '2,13p' "$0" | sed 's/^# \{0,1\}//'
	exit 1
fi
mkdir -p "$1"
cd "$1"

# The extensions, whatever the default configuration of this openssl; and what `openssl ca` asks, the only command that
# gives a certificate dates of the past with every openssl
cat > certificates.cnf <<'CONFIGURATION'
[req]
distinguished_name = name
[name]
[authority]
basicConstraints = critical, CA:TRUE
keyUsage = critical, keyCertSign, cRLSign
subjectKeyIdentifier = hash
[local]
basicConstraints = critical, CA:FALSE
keyUsage = critical, digitalSignature
extendedKeyUsage = serverAuth, clientAuth
subjectAltName = IP:127.0.0.1, DNS:localhost
[remote]
basicConstraints = critical, CA:FALSE
keyUsage = critical, digitalSignature
extendedKeyUsage = serverAuth, clientAuth
subjectAltName = DNS:elsewhere.example.org
[ca]
default_ca = signing
[signing]
new_certs_dir = .
database = index.txt
serial = serial.txt
default_md = sha256
policy = any
unique_subject = no
[any]
commonName = supplied
CONFIGURATION

key() {
	openssl ecparam -name prime256v1 -genkey -noout -out "$1.sec1" 2> /dev/null
	openssl pkcs8 -topk8 -nocrypt -in "$1.sec1" -out "$1.key"
	rm -f "$1.sec1"
}

authority() {
	key "$2"
	openssl req -x509 -new -key "$2.key" -days 2 -config certificates.cnf -extensions authority -subj "/CN=$1" \
		-out "$2.crt"
}

# signed <name> <authority> <extensions> <dates...>
signed() {
	local l_name="$1" l_authority="$2" l_extensions="$3"
	shift 3
	key "${l_name}"
	openssl req -new -key "${l_name}.key" -config certificates.cnf -subj "/CN=${l_name}" -out "${l_name}.csr"
	openssl ca -batch -notext -config certificates.cnf -cert "${l_authority}.crt" -keyfile "${l_authority}.key" \
		-extensions "${l_extensions}" "$@" -in "${l_name}.csr" -out "${l_name}.crt" 2> /dev/null
	rm -f "${l_name}.csr"
}

rm -f index.txt*
: > index.txt
echo 1000 > serial.txt
authority "CPPActressMAS test authority" ca
authority "CPPActressMAS other authority" other-ca
signed member ca local -days 2
signed elsewhere ca remote -days 2
signed expired ca local -startdate 20200101000000Z -enddate 20200102000000Z
signed stranger other-ca local -days 2
openssl verify -CAfile ca.crt member.crt elsewhere.crt > /dev/null
if openssl verify -CAfile ca.crt expired.crt > /dev/null 2>&1; then
	echo "expired.crt is still valid" >&2
	exit 1
fi
rm -f ca.key other-ca.key certificates.cnf index.txt* serial.txt* ./*.pem
echo "certificates: $(pwd)"
