"""Regenerate the deterministic local TLS certificate fixtures for tests.

The generated certificates are test-only. They are committed so tests do not
need OpenSSL at runtime. All certificates have a long validity window unless
the fixture's purpose is an expired certificate.

Usage: python tests/tools/generate_networking_fixtures.py OUT_DIR
"""

import os
import subprocess
import sys


def run(*args, cwd=None):
    subprocess.run(args, check=True, cwd=cwd, stdout=subprocess.DEVNULL,
                   stderr=subprocess.DEVNULL)


def main():
    if len(sys.argv) != 2:
        print("usage: generate_networking_fixtures.py OUT_DIR")
        return 2
    out = os.path.abspath(sys.argv[1])
    os.makedirs(out, exist_ok=True)
    tmp = os.path.join(out, ".tmp-gen")
    os.makedirs(tmp, exist_ok=True)

    def path(name):
        return os.path.join(out, name)

    def tmp_path(name):
        return os.path.join(tmp, name)

    ca_key = tmp_path("test_ca.key")
    ca_pem = path("test_ca.pem")
    run("openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes",
        "-keyout", ca_key, "-out", ca_pem, "-days", "3650",
        "-subj", "/CN=Nirqoba Test Root CA/O=Nirqoba Tests",
        "-addext", "basicConstraints=critical,CA:TRUE",
        "-addext", "keyUsage=critical,keyCertSign,cRLSign")
    run("openssl", "x509", "-in", ca_pem, "-outform", "DER",
        "-out", path("test_ca.der"))

    untrusted_ca_key = tmp_path("untrusted_ca.key")
    untrusted_ca_pem = path("untrusted_ca.pem")
    run("openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes",
        "-keyout", untrusted_ca_key, "-out", untrusted_ca_pem,
        "-days", "3650", "-subj", "/CN=Nirqoba Untrusted CA/O=Nirqoba Tests",
        "-addext", "basicConstraints=critical,CA:TRUE",
        "-addext", "keyUsage=critical,keyCertSign,cRLSign")

    def issue(stem, ca_key_path, ca_cert_path, subject, san,
              not_before=None, not_after=None, days="3650"):
        key = path(stem + ".key")
        csr = tmp_path(stem + ".csr")
        cert = path(stem + ".pem")
        ext = tmp_path(stem + ".ext")
        with open(ext, "w", encoding="ascii") as handle:
            handle.write("basicConstraints=critical,CA:FALSE\n")
            handle.write("keyUsage=critical,digitalSignature,keyEncipherment\n")
            handle.write("extendedKeyUsage=serverAuth\n")
            handle.write("subjectAltName=" + san + "\n")
        run("openssl", "req", "-newkey", "rsa:2048", "-nodes",
            "-keyout", key, "-out", csr, "-subj", subject)
        args = ["openssl", "x509", "-req", "-in", csr, "-CA", ca_cert_path,
                "-CAkey", ca_key_path, "-CAcreateserial", "-out", cert,
                "-extfile", ext]
        if not_before and not_after:
            args += ["-not_before", not_before, "-not_after", not_after]
        else:
            args += ["-days", days]
        run(*args)

    issue("server", ca_key, ca_pem, "/CN=localhost/O=Nirqoba Tests",
          "DNS:localhost,IP:127.0.0.1,IP:::1")
    issue("wrong_host", ca_key, ca_pem, "/CN=wrong.example/O=Nirqoba Tests",
          "DNS:wrong.example")
    issue("expired", ca_key, ca_pem, "/CN=localhost/O=Nirqoba Tests",
          "DNS:localhost,IP:127.0.0.1",
          not_before="20200101000000Z", not_after="20200102000000Z")
    issue("untrusted", untrusted_ca_key, untrusted_ca_pem,
          "/CN=localhost/O=Nirqoba Tests", "DNS:localhost,IP:127.0.0.1")

    # Remove temporary build artifacts; keep only the published PEM/DER files.
    for root, dirs, files in os.walk(tmp, topdown=False):
        for name in files:
            os.remove(os.path.join(root, name))
        for name in dirs:
            os.rmdir(os.path.join(root, name))
    os.rmdir(tmp)
    print("generated certificates in " + out)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
