# TLS client (`tls`)

`lib/std/tls.nrqba` provides the verified TLS client transport used by `tls`
and `http`. It wraps the existing platform TLS stacks: Windows Schannel on
Windows and OpenSSL on Linux. Nirqoba does not implement a second TLS record
layer or a custom handshake protocol.

## 1. Security policy

- **Protocol versions:** TLS 1.2 and TLS 1.3 only. SSLv2, SSLv3, TLS 1.0 and
  TLS 1.1 are disabled in the Windows Schannel backend and rejected by the
  Linux OpenSSL backend (`min=TLS1.2`, `max=TLS1.3`).
- **Cipher suites:** the backend provider policy is selected with
  `SCH_USE_STRONG_CRYPTO` on Windows and security level 2 with a strong
  TLS 1.2 cipher list and TLS 1.3 ciphersuites on Linux. Nirqoba does not
  enable export, NULL, RC4, DES, legacy MAC or anonymous suites.
- **Verification:** certificate-chain and hostname verification are always
  enabled. There is no option to disable verification in `ClientConfig` or in
  `TlsStream.connect`. The provider validates certificate validity time,
  chain policy and server usage; wrong-host, expired and untrusted
  certificates are rejected.
- **Trust configuration:** `tls.default_config()` uses the platform system
  trust store. `tls.custom_ca_config(pem)` trusts only the supplied PEM (or DER
  accepted by the provider) CA certificate(s) while still requiring chain and
  hostname verification. System roots are not implicitly added when a custom
  CA bundle is supplied. Empty custom CA input is rejected with
  `InvalidConfiguration`.
- **Renegotiation:** the OpenSSL backend disables renegotiation; the Schannel
  backend handles post-handshake TLS 1.3 messages through its existing provider
  path and does not offer a configuration knob to weaken the policy.

Policy metadata can be queried for diagnostics and tests:

```nrqba
import tls;

print(tls.min_protocol_version());   // "TLS 1.2"
print(tls.max_protocol_version());   // "TLS 1.3"
print(tls.cipher_policy());          // provider-specific strong-suite descriptor
print(tls.policy_summary());         // protocol range, verify=required, ciphers
```

## 2. Connection API

```nrqba
import fs;
import result;
import tls;

let result.Result<string_owned, int> ca = fs.read_text("ca.pem");
switch (ca) {
    case Result.Ok(string_owned pem): {
        let result.Result<tls.ClientConfig, tls.TlsError> made =
            tls.custom_ca_config(pem);
        switch (made) {
            case Result.Ok(tls.ClientConfig config): {
                let result.Result<tls.TlsStream, tls.TlsError> connected =
                    tls.TlsStream.connect("example.test", 443, &config);
                switch (connected) {
                    case Result.Ok(tls.TlsStream stream): {
                        var tls.TlsStream s = stream;
                        s.set_read_timeout(5000);
                        s.set_write_timeout(5000);
                        // use s.write_text / s.read / s.close
                        s.close();
                    }
                    case Result.Err(tls.TlsError error): {
                        print(tls.error_name(error));
                    }
                }
            }
            case Result.Err(tls.TlsError error): { }
        }
    }
    case Result.Err(int code): { }
}
```

`tls.TlsStream.connect(host, port, config)` performs DNS resolution, TCP
connect, TLS handshake, certificate-chain validation and hostname verification.
`tls.TlsStream.connect_default(host, port)` uses the system trust store.
Invalid ports, empty hosts, negative connect timeouts and invalid trust modes
return `InvalidConfiguration` before network work starts.

Timeouts are in milliseconds. `connect_timeout_ms` bounds the connect and TLS
handshake, read and write timeouts bound each operation, and a negative
read/write timeout waits without a deadline. `TlsStream.close()` releases the
native TLS and TCP resources deterministically; `TlsStream` also implements
`Drop` cleanup. A closed stream reports `Closed`/`IoError` rather than silently
reconnecting.

`TlsError` distinguishes configuration, resolution, connection, timeout,
closed/reset, handshake, certificate rejection and I/O failures. Error detail
codes come from the platform provider; no key material or handshake secret is
exposed in error values or diagnostics.

## 3. Runtime capability mediation

For programs that enforce S2 runtime capabilities, use
`tls.TlsStream.connect_runtime(authority, host, port, config)`:

- `authority` is a `capability.RuntimeCapability` granted by
  `capability.bind("tls.connect", "host:port", ttl_ms)`.
- The NVE runtime operation `tls.connect` maps to capability `net.connect`.
  Under `--nve-policy=enforce`, the module must cover `net.connect` with its
  capability declaration (or the corresponding runtime policy must allow the
  operation).
- The runtime validates the handle's registry entry, exact `host:port`
  resource, operation, lease and revocation state before calling the same
  verified TLS connect implementation. Authority failures return
  `TlsError.AuthorityDenied(code)` with the runtime's negative capability error
  code. A wrong destination, expired lease, revoked grant or released handle
  fails closed; there is no fallback to an unmediated connection.
- The runtime capability layer does not weaken certificate verification.
  Wrong-host, expired, untrusted and downgraded handshakes still fail with
  their normal TLS error (`CertificateRejected`/`HandshakeFailed`).

See `docs/nve/RUNTIME_CAPABILITY_API.md` for the complete authority handle
lifecycle and error codes.

## 4. Limits and qualification

- TLS client transport only; Nirqoba does not expose a TLS server API here.
- The HTTP module uses the same verified TLS client. Protocol-specific limits
  such as redirect policy belong to `http`, not to `tls`.
- Certificate revocation checking (CRL/OCSP) is not separately configured or
  guaranteed by Nirqoba beyond the platform provider's chain policy. Do not
  claim revocation checking as a Nirqoba guarantee.
- The TLS backend selection, cipher lists and chain-policy details are owned by
  the platform provider. Policy metadata describes the configured policy; it
  does not enumerate every suite disabled by the OS.
- **Windows x86_64** Schannel backend is qualified in the S4 milestone.
- **Linux** OpenSSL backend is source-mirrored and compiled but not qualified
  in this milestone; policy behavior on Linux is not independently measured.
- Debug configuration is unsupported by design.
- No application-level replay protection, custom framing or secure-channel
  protocol is added on top of TLS. Use TLS for transport security, and use
  `crypto` AEAD primitives only with an application-defined nonce, framing and
  replay design.
