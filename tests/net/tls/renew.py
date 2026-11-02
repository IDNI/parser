#!/usr/bin/env python3

import datetime
import ipaddress
from pathlib import Path

from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import rsa
from cryptography.x509.oid import ExtendedKeyUsageOID, NameOID


def new_key(path):
    key = rsa.generate_private_key(public_exponent=65537, key_size=2048)
    path.write_bytes(key.private_bytes(
        serialization.Encoding.PEM,
        serialization.PrivateFormat.PKCS8,
        serialization.NoEncryption()))
    return key


def name(common_name):
    return x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, common_name)])


def key_usage(**flags):
    names = ("digital_signature", "content_commitment", "key_encipherment",
             "data_encipherment", "key_agreement", "key_cert_sign", "crl_sign",
             "encipher_only", "decipher_only")
    return x509.KeyUsage(**{n: flags.get(n, False) for n in names})


def main():
    root = Path(__file__).resolve().parent
    start = datetime.datetime.now(datetime.timezone.utc).replace(microsecond=0)
    today = start.date()
    try:
        end = today.replace(year=today.year + 10)
    except ValueError:
        end = today.replace(year=today.year + 10, day=28)
    stop = start + datetime.timedelta(days=(end - today).days)

    ca_key = new_key(root / "ca-key.pem")
    ca_name = name("Parser transport test CA")
    ca_key_id = x509.SubjectKeyIdentifier.from_public_key(ca_key.public_key())
    ca = (x509.CertificateBuilder()
          .subject_name(ca_name).issuer_name(ca_name)
          .public_key(ca_key.public_key()).serial_number(1)
          .not_valid_before(start).not_valid_after(stop)
          .add_extension(x509.BasicConstraints(ca=True, path_length=None),
                         critical=True)
          .add_extension(key_usage(key_cert_sign=True, crl_sign=True),
                         critical=True)
          .add_extension(ca_key_id, critical=False)
          .sign(ca_key, hashes.SHA256()))
    (root / "ca.pem").write_bytes(ca.public_bytes(serialization.Encoding.PEM))

    for serial, file, host, san in (
        (2, "server", "localhost",
         [x509.DNSName("localhost"),
          x509.IPAddress(ipaddress.ip_address("127.0.0.1"))]),
        (3, "other", "other.invalid", [x509.DNSName("other.invalid")]),
        # The host check must not take the common name.
        (4, "common-name", "localhost", None),
    ):
        key = new_key(root / f"{file}-key.pem")
        cert = (x509.CertificateBuilder()
                .subject_name(name(host)).issuer_name(ca_name)
                .public_key(key.public_key()).serial_number(serial)
                .not_valid_before(start).not_valid_after(stop)
                .add_extension(x509.BasicConstraints(ca=False, path_length=None),
                               critical=True)
                .add_extension(key_usage(digital_signature=True,
                                         key_encipherment=True), critical=True)
                .add_extension(x509.ExtendedKeyUsage(
                    [ExtendedKeyUsageOID.SERVER_AUTH]), critical=False))
        if san is not None:
            cert = cert.add_extension(x509.SubjectAlternativeName(san),
                                      critical=False)
        cert = (cert
                .add_extension(x509.SubjectKeyIdentifier.from_public_key(
                    key.public_key()), critical=False)
                .add_extension(x509.AuthorityKeyIdentifier
                               .from_issuer_subject_key_identifier(ca_key_id),
                               critical=False)
                .sign(ca_key, hashes.SHA256()))
        (root / f"{file}.pem").write_bytes(
            cert.public_bytes(serialization.Encoding.PEM))

    for file in ("ca", "server", "other", "common-name"):
        cert = x509.load_pem_x509_certificate((root / f"{file}.pem").read_bytes())
        print(f"{file}.pem: notBefore={cert.not_valid_before_utc:%b %d %H:%M:%S %Y} GMT"
              f" notAfter={cert.not_valid_after_utc:%b %d %H:%M:%S %Y} GMT")


if __name__ == "__main__":
    main()
