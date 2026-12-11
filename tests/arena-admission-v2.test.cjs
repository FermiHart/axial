'use strict';
/* Campaign ARENA-30 W07: signed admission + durable revocation. */
const test = require('node:test');
const assert = require('node:assert/strict');
const crypto = require('node:crypto');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const {execFileSync} = require('node:child_process');
const {createLoader, signManifest, SCHEMA} = require('../runtime/arena-admission-v2.cjs');

const root = path.resolve(__dirname, '..');

function rawPkHex(publicKey) {
  const jwk = publicKey.export({format: 'jwk'});
  return Buffer.from(jwk.x, 'base64url').toString('hex');
}

let policyBytes; let keys; let otherKeys; let tmp;
test.before(() => {
  tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'arena-admission-'));
  const programPath = path.join(tmp, 'admit_challenge.json');
  execFileSync('node', ['tools/portable-decision-build.cjs',
    'examples/arena/admit_challenge.axi', programPath], {cwd: root, stdio: 'pipe'});
  policyBytes = fs.readFileSync(programPath);
  keys = crypto.generateKeyPairSync('ed25519');
  otherKeys = crypto.generateKeyPairSync('ed25519');
});

function manifestFor(privateKey, publicKey, overrides = {}) {
  const digest = crypto.createHash('sha256').update(policyBytes).digest('hex');
  return signManifest({
    id: 'arena/admit-challenge',
    schema: SCHEMA,
    version: 1,
    digest,
    producerPk: rawPkHex(publicKey),
    ...overrides,
  }, privateKey);
}

const FACTS = {authenticated: true, exists: true, signatureValid: true,
  lawsGreen: true, capsWithinPolicy: true, fuelWithinBudget: true,
  freshInstance: true, recorderReady: true};

test('signed manifest admits and evaluates', () => {
  const loader = createLoader({trustedPks: [rawPkHex(keys.publicKey)]});
  const res = loader.admit(manifestFor(keys.privateKey, keys.publicKey), policyBytes);
  assert.equal(res.ok, true);
  const allow = loader.evaluate(res.handle, FACTS, {fuel: 64});
  assert.equal(allow.outcome, 'allow');
  assert.equal(allow.policyId, 'arena/admit-challenge');
  const deny = loader.evaluate(res.handle, {...FACTS, lawsGreen: false}, {fuel: 64});
  assert.equal(deny.outcome, 'deny');
  assert.equal(deny.decision.reason, 'LawsRed');
});

test('tampered bytes, forged signature, and untrusted producer refuse', () => {
  const loader = createLoader({trustedPks: [rawPkHex(keys.publicKey)]});
  const tampered = Buffer.from(policyBytes);
  tampered[tampered.length - 2] ^= 1;
  assert.deepEqual(
    loader.admit(manifestFor(keys.privateKey, keys.publicKey), tampered),
    {ok: false, reason: 'BadDigest'});
  const forged = manifestFor(otherKeys.privateKey, keys.publicKey);
  assert.equal(loader.admit(forged, policyBytes).reason, 'BadSignature');
  const untrusted = manifestFor(otherKeys.privateKey, otherKeys.publicKey);
  assert.equal(loader.admit(untrusted, policyBytes).reason, 'UntrustedProducer');
});

test('revocation is monotonic, durable, and fails closed', () => {
  const file = path.join(tmp, 'revoked.txt');
  const loader = createLoader({
    trustedPks: [rawPkHex(keys.publicKey)], revocationFile: file});
  const res = loader.admit(manifestFor(keys.privateKey, keys.publicKey), policyBytes);
  assert.equal(res.ok, true);
  assert.equal(loader.revoke('arena/admit-challenge'), true);
  const refused = loader.evaluate(res.handle, FACTS, {fuel: 64});
  assert.equal(refused.outcome, 'refused');
  assert.equal(refused.reason, 'Revoked');
  assert.equal(loader.admit(manifestFor(keys.privateKey, keys.publicKey), policyBytes).reason,
               'Revoked');
  const restarted = createLoader({
    trustedPks: [rawPkHex(keys.publicKey)], revocationFile: file});
  assert.equal(restarted.isRevoked('arena/admit-challenge'), true);
  assert.equal(restarted.admit(manifestFor(keys.privateKey, keys.publicKey), policyBytes).reason,
               'Revoked');
});
