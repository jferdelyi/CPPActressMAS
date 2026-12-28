# Certificates, in five minutes

A certificate does two things: nobody reads what crosses the network, and nobody joins without one that **your** authority
signed. This page makes them with `openssl`, which macOS and Linux have. Copy the options as they are: without them, some
versions make certificates that the others refuse.

You need one authority for the whole system, and one certificate for each machine.

## 1. The authority, once

``` bash
openssl ecparam -name prime256v1 -genkey -noout -out ca.key
openssl req -x509 -new -sha256 -key ca.key -days 3650 -subj "/CN=my-simulation" -out ca.crt \
	-addext "basicConstraints=critical,CA:TRUE" -addext "keyUsage=critical,keyCertSign" -addext "subjectKeyIdentifier=hash"
```

`ca.crt` goes to every machine. **`ca.key` stays with you**: whoever has it lets anyone in.

## 2. A certificate, for each machine

Here the machine `north`, at the address 10.0.0.2. Write its real names and addresses: the others check them.

``` bash
openssl ecparam -name prime256v1 -genkey -noout | openssl pkcs8 -topk8 -nocrypt -out north.key
openssl req -new -key north.key -subj "/CN=north" -out north.csr
printf 'subjectAltName=DNS:north.local,IP:10.0.0.2\nauthorityKeyIdentifier=keyid\nextendedKeyUsage=serverAuth,clientAuth\n' > north.ext
openssl x509 -req -sha256 -in north.csr -CA ca.crt -CAkey ca.key -CAcreateserial -days 365 -extfile north.ext -out north.crt
openssl verify -CAfile ca.crt north.crt
```

The last line answers `north.crt: OK`. Then `chmod 600 north.key`, and give the machine three files: `ca.crt`, `north.crt`
and `north.key`. Never commit a key.

## 3. Use them

The same three names everywhere.

**Zenoh, between environments.** All three files, on every machine: each one proves who it is. Any missing or wrong file is
an error, never a link in clear.

``` cpp
cam::transports::enable_all();
cam::Environment l_north({.m_network = {.m_protocol = cam::Protocol::Zenoh,
										.m_host = "10.0.0.2",
										.m_ca_file = "ca.crt",
										.m_certificate_file = "north.crt",
										.m_key_file = "north.key"}});
```

**MQTT, through a broker.** `Protocol::Mqtts`, and `m_ca_file` if your authority signed the broker. The two others only if
the broker asks its clients for a certificate.

**REST, in HTTPS.** Two files are enough to encrypt; `m_client_ca_file` also asks each client for a certificate:

``` cpp
auto l_web = std::make_shared<cam::RestAdapter>("web", cam::RestAdapterConfig{
	.m_host = "10.0.0.2",
	.m_port = 8443,
	.m_certificate_file = "north.crt",
	.m_key_file = "north.key",
	.m_client_ca_file = "ca.crt",
	.m_ask = {{"/v1/site/state", "state"}}});
l_environment.attach(l_web);
```

``` bash
curl --cacert ca.crt --cert south.crt --key south.key https://10.0.0.2:8443/v1/site/state
```

The `curl` of macOS fails there (error 35) when a client certificate is asked: add `--tls-max 1.2`.

**The tools**, `cam` and `cam-console`: the same files in the address of the network, `?ca=ca.crt&cert=south.crt&key=south.key`
([how](../tools/cam/README.md)).

## What it does not do

- **Between Zenoh programs, the authority is checked, not the name**: every holder of a certificate you signed is trusted, and
  one of them can pass for another. Sign for your machines only.
- **There is no list of refused certificates.** To put someone out, make a new authority. Short lives (`-days`) help.
- **An expired certificate stops the connections.** Note the date.
- **The server of ActressMAS in C# knows no certificate.** It listens on its own machine only.
