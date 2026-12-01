#!/bin/sh
# tests/ty/net/pki.sh DIR - a throwaway PKI for the TLS tests: a root CA
# (RSA 2048), an intermediate (P-384), and two server certificates for
# tls.test, 127.0.0.1 and 10.0.2.2: A (RSA 2048, signed by the root) and
# B (P-256, signed by the intermediate with ecdsa-with-SHA384); and two
# bad ones: C, signed by a forged root (the real root's name, another
# key; without key identifiers, so only the signature tells), and D,
# from the real root but expired in 2021. Valid from 2020
# to 2099 otherwise, so the guest's clock does not matter. Needs an
# OpenSSL with -not_before (3.4 or later; OPENSSL=... picks one).
set -e
D=$1
O=${OPENSSL:-openssl}
mkdir -p $D
cd $D
NB="-not_before 20200101000000Z -not_after 20991231235959Z"
cat > ext.cnf <<'EOF'
[root]
basicConstraints = critical, CA:TRUE
keyUsage = critical, keyCertSign, cRLSign
subjectKeyIdentifier = hash
[inter]
basicConstraints = critical, CA:TRUE, pathlen:0
keyUsage = critical, keyCertSign, cRLSign
subjectKeyIdentifier = hash
authorityKeyIdentifier = keyid
[leaf]
basicConstraints = critical, CA:FALSE
keyUsage = critical, digitalSignature, keyEncipherment
extendedKeyUsage = serverAuth
subjectAltName = DNS:tls.test, IP:127.0.0.1, IP:10.0.2.2
subjectKeyIdentifier = hash
authorityKeyIdentifier = keyid
[forgedroot]
basicConstraints = critical, CA:TRUE
keyUsage = critical, keyCertSign, cRLSign
[forgedleaf]
basicConstraints = critical, CA:FALSE
keyUsage = critical, digitalSignature, keyEncipherment
extendedKeyUsage = serverAuth
subjectAltName = DNS:tls.test, IP:127.0.0.1, IP:10.0.2.2
EOF
$O genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:2048 -out root.key 2>/dev/null
$O req -new -key root.key -subj "/CN=trinix test root" -out root.csr
$O x509 -req -in root.csr -key root.key -sha256 $NB -extfile ext.cnf -extensions root -out ca.pem 2>/dev/null
$O genpkey -algorithm EC -pkeyopt ec_paramgen_curve:P-384 -out inter.key
$O req -new -key inter.key -subj "/CN=trinix test intermediate" -out inter.csr
$O x509 -req -in inter.csr -CA ca.pem -CAkey root.key -sha256 $NB -extfile ext.cnf -extensions inter -out inter.pem 2>/dev/null
$O genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:2048 -out a.key 2>/dev/null
$O req -new -key a.key -subj "/CN=tls.test" -out a.csr
$O x509 -req -in a.csr -CA ca.pem -CAkey root.key -sha256 $NB -extfile ext.cnf -extensions leaf -out a.pem 2>/dev/null
$O genpkey -algorithm EC -pkeyopt ec_paramgen_curve:P-256 -out b.key
$O req -new -key b.key -subj "/CN=tls.test" -out b.csr
$O x509 -req -in b.csr -CA inter.pem -CAkey inter.key -sha384 $NB -extfile ext.cnf -extensions leaf -out b.crt 2>/dev/null
cat b.crt inter.pem > b.pem
$O genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:2048 -out forged.key 2>/dev/null
$O req -new -key forged.key -subj "/CN=trinix test root" -out forged.csr
$O x509 -req -in forged.csr -key forged.key -sha256 $NB -extfile ext.cnf -extensions forgedroot -out forged.pem 2>/dev/null
$O req -new -key a.key -subj "/CN=tls.test" -out c.csr
$O x509 -req -in c.csr -CA forged.pem -CAkey forged.key -sha256 $NB -extfile ext.cnf -extensions forgedleaf -out c.pem 2>/dev/null
$O x509 -req -in a.csr -CA ca.pem -CAkey root.key -sha256 -not_before 20200101000000Z -not_after 20210101000000Z \
    -extfile ext.cnf -extensions leaf -out d.pem 2>/dev/null
