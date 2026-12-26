// `npm run cert`: a local certificate authority and a server certificate for
// HTTPS on this computer and the local network (VISIONX_HTTPS=1).
//
// Why: phones treat http://192.168.x.x as an insecure page. Web Bluetooth
// (Chrome on Android) and "install as app" need https:// there. The local CA
// signs a certificate for this computer's names and current LAN addresses;
// you install the CA certificate (ca.crt, public) on your phone once.
//
// Safety: the CA can only vouch for localhost, *.local names and private
// network addresses (X.509 name constraints), so even a leaked ca.key could
// not impersonate public websites to a device that trusts it. Keys are
// written with mode 0600 into certs/, which git ignores. Re-run after the
// computer's LAN address changes; the CA is kept, so phones stay set up.

import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { lanAddresses } from '../server/access.js';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const dir = process.env.VISIONX_CERT_DIR ? path.resolve(process.env.VISIONX_CERT_DIR) : path.join(root, 'certs');
fs.mkdirSync(dir, { recursive: true, mode: 0o700 });
const f = (/** @type {string} */ name) => path.join(dir, name);
const openssl = (/** @type {string[]} */ args) => execFileSync('openssl', args, { stdio: ['ignore', 'pipe', 'pipe'] }).toString();

const host = os.hostname().toLowerCase().replace(/\.local$/, '').replace(/[^a-z0-9-]/g, '-');
const addresses = lanAddresses();

const caConfig = `
[req]
distinguished_name = dn
prompt = no
[dn]
CN = VisionX Companion local CA (${host})
[v3_ca]
basicConstraints = critical, CA:TRUE, pathlen:0
keyUsage = critical, keyCertSign, cRLSign
subjectKeyIdentifier = hash
nameConstraints = critical, permitted;DNS:localhost, permitted;DNS:local, permitted;IP:127.0.0.0/255.0.0.0, permitted;IP:10.0.0.0/255.0.0.0, permitted;IP:172.16.0.0/255.240.0.0, permitted;IP:192.168.0.0/255.255.0.0, permitted;IP:169.254.0.0/255.255.0.0
`;

const san = ['DNS:localhost', `DNS:${host}.local`, 'IP:127.0.0.1', ...addresses.map((a) => `IP:${a}`)].join(', ');
const serverExt = `
[v3_server]
basicConstraints = critical, CA:FALSE
keyUsage = critical, digitalSignature
extendedKeyUsage = serverAuth
subjectKeyIdentifier = hash
authorityKeyIdentifier = keyid
subjectAltName = ${san}
`;

const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'visionx-cert-'));
try {
  if (!fs.existsSync(f('ca.key')) || !fs.existsSync(f('ca.crt'))) {
    fs.writeFileSync(path.join(tmp, 'ca.cnf'), caConfig);
    openssl(['ecparam', '-name', 'prime256v1', '-genkey', '-noout', '-out', f('ca.key')]);
    fs.chmodSync(f('ca.key'), 0o600);
    openssl(['req', '-x509', '-new', '-key', f('ca.key'), '-sha256', '-days', '825', '-out', f('ca.crt'), '-config', path.join(tmp, 'ca.cnf'), '-extensions', 'v3_ca']);
    console.log(`Created the local CA: ${f('ca.crt')}`);
  } else {
    console.log(`Using the existing local CA: ${f('ca.crt')}`);
  }

  fs.writeFileSync(path.join(tmp, 'server.cnf'), serverExt);
  openssl(['ecparam', '-name', 'prime256v1', '-genkey', '-noout', '-out', f('server.key')]);
  fs.chmodSync(f('server.key'), 0o600);
  openssl(['req', '-new', '-key', f('server.key'), '-subj', '/CN=VisionX Companion', '-out', path.join(tmp, 'server.csr')]);
  // 397 days: Apple platforms reject longer-lived TLS server certificates.
  openssl([
    'x509', '-req', '-in', path.join(tmp, 'server.csr'), '-CA', f('ca.crt'), '-CAkey', f('ca.key'),
    '-CAserial', path.join(tmp, 'ca.srl'), '-CAcreateserial', '-sha256', '-days', '397',
    '-out', f('server.crt'), '-extfile', path.join(tmp, 'server.cnf'), '-extensions', 'v3_server',
  ]);
  openssl(['verify', '-CAfile', f('ca.crt'), f('server.crt')]);
  const fingerprint = openssl(['x509', '-in', f('ca.crt'), '-noout', '-fingerprint', '-sha256']).trim();
  console.log(`Server certificate for: ${san.replace(/DNS:|IP:/g, '')}`);
  console.log(`CA ${fingerprint}`);
  console.log('');
  console.log('Next: set VISIONX_HTTPS=1 (and VISIONX_ACCESS=lan for phones) in .env and restart the server.');
  console.log('Then install the CA certificate on the phone (README: "HTTPS on a phone").');
} finally {
  fs.rmSync(tmp, { recursive: true, force: true });
}
