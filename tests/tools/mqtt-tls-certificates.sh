#!/usr/bin/env bash
# The certificates of the MQTT broker that the tests reach over TLS: an authority, the certificate of the broker it
# signs (for 127.0.0.1 and localhost) and its key, and another authority that signs nothing, which a client must refuse.
# Made again at each start of the broker, valid two days, never committed.
#
# Usage: tests/tools/mqtt-tls-certificates.sh <folder>
#   writes ca.crt, server.crt, server.key and other-ca.crt in the folder (created if missing); the broker listens with
#   cafile ca.crt, certfile server.crt and keyfile server.key; the tests take ca.crt (CAM_MQTT_CA_FILE) and
#   other-ca.crt (CAM_MQTT_OTHER_CA_FILE)
set -euo pipefail

if [ $# -ne 1 ] || [ "$1" = -h ] || [ "$1" = --help ]; then
	sed -n '2,9p' "$0" | sed 's/^# \{0,1\}//'
	exit 1
fi
mkdir -p "$1"
cd "$1"

# The extensions of an authority and of a server, whatever the default configuration of this openssl
cat > certificates.cnf <<'CONFIGURATION'
[req]
distinguished_name = name
[name]
[authority]
basicConstraints = critical, CA:TRUE
keyUsage = critical, keyCertSign, cRLSign
subjectKeyIdentifier = hash
[server]
basicConstraints = critical, CA:FALSE
keyUsage = critical, digitalSignature, keyEncipherment
extendedKeyUsage = serverAuth
subjectAltName = IP:127.0.0.1, DNS:localhost
CONFIGURATION

authority() {
	openssl req -x509 -newkey rsa:2048 -nodes -days 2 -config certificates.cnf -extensions authority -subj "/CN=$1" \
		-keyout "$2.key" -out "$2.crt" 2> /dev/null
}

authority "CPPActressMAS test authority" ca
authority "CPPActressMAS other authority" other-ca
openssl req -new -newkey rsa:2048 -nodes -config certificates.cnf -subj "/CN=127.0.0.1" \
	-keyout server.key -out server.csr 2> /dev/null
openssl x509 -req -in server.csr -CA ca.crt -CAkey ca.key -CAcreateserial -days 2 -extfile certificates.cnf \
	-extensions server -out server.crt 2> /dev/null
# Read by the broker, which runs under its own user in its container
chmod 644 server.key
openssl verify -CAfile ca.crt server.crt > /dev/null
rm -f server.csr ca.srl ca.key other-ca.key certificates.cnf
echo "certificates: $(pwd)"
