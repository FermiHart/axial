'use strict';
/*
 * Arena policy admission v2 (campaign ARENA-30 W07).
 *
 * Signed successor to games-admission-v1 for arena decision policies:
 * a policy artifact (portable-decision-v2 JSON) is admitted only when a
 * pinned producer key signed the manifest binding id+schema+version+
 * digest, the bytes hash to that digest, and the id is not revoked.
 * Revocation is monotonic and optionally persisted (append-only file),
 * so a compromised policy stays refused across restarts. Evaluation of
 * a revoked handle fails closed with a typed refusal, never a decision.
 */
const crypto = require('node:crypto');
const fs = require('node:fs');
const AxialPortableDecisionV2 = require('./portable-decision-v2.js');

const SCHEMA = 'axial.arena-policy.v1';
const DOMAIN = 'AXIAL-ARENA-ADMISSION-v1';
const MAX_POLICIES = 256;
const MAX_POLICY_BYTES = 64 * 1024;
const ED25519_SPKI_PREFIX = Buffer.from('302a300506032b6570032100', 'hex');

function sha256Hex(bytes) {
  return crypto.createHash('sha256').update(bytes).digest('hex');
}

function payloadFor(manifest) {
  return Buffer.from(
    [DOMAIN, manifest.id, manifest.schema, String(manifest.version),
     manifest.digest, manifest.producerPk].join('\n') + '\n', 'utf8');
}

function publicKeyFromRawHex(pkHex) {
  if (typeof pkHex !== 'string' || !/^[0-9a-f]{64}$/.test(pkHex)) return null;
  const der = Buffer.concat([ED25519_SPKI_PREFIX, Buffer.from(pkHex, 'hex')]);
  try {
    return crypto.createPublicKey({key: der, format: 'der', type: 'spki'});
  } catch {
    return null;
  }
}

function verifyManifestSignature(manifest) {
  const key = publicKeyFromRawHex(manifest.producerPk);
  if (!key) return false;
  if (typeof manifest.signature !== 'string' || !/^[0-9a-f]{128}$/.test(manifest.signature)) return false;
  try {
    return crypto.verify(null, payloadFor(manifest), key,
                         Buffer.from(manifest.signature, 'hex'));
  } catch {
    return false;
  }
}

function signManifest(fields, privateKey) {
  const manifest = {...fields};
  manifest.signature = crypto.sign(null, payloadFor(manifest), privateKey).toString('hex');
  return manifest;
}

function createLoader(options = {}) {
  const trustedPks = new Set(options.trustedPks || []);
  const revocationFile = options.revocationFile || null;
  const revoked = new Set();
  const handles = new Map();
  if (revocationFile && fs.existsSync(revocationFile)) {
    for (const line of fs.readFileSync(revocationFile, 'utf8').split('\n')) {
      const id = line.trim();
      if (id) revoked.add(id);
    }
  }

  function admit(manifest, bytes) {
    const refuse = (reason) => Object.freeze({ok: false, reason});
    if (!manifest || typeof manifest !== 'object') return refuse('SchemaInvalid');
    const {id, schema, version, digest, producerPk} = manifest;
    if (typeof id !== 'string' || id.length === 0 || id.length > 128) return refuse('SchemaInvalid');
    if (schema !== SCHEMA) return refuse('SchemaInvalid');
    if (!Number.isInteger(version) || version < 1) return refuse('SchemaInvalid');
    if (typeof digest !== 'string' || !/^[0-9a-f]{64}$/.test(digest)) return refuse('SchemaInvalid');
    if (!Buffer.isBuffer(bytes) && !(bytes instanceof Uint8Array)) return refuse('SchemaInvalid');
    if (bytes.length === 0 || bytes.length > MAX_POLICY_BYTES) return refuse('SchemaInvalid');
    if (revoked.has(id)) return refuse('Revoked');
    if (!trustedPks.has(producerPk)) return refuse('UntrustedProducer');
    if (sha256Hex(bytes) !== digest) return refuse('BadDigest');
    if (!verifyManifestSignature(manifest)) return refuse('BadSignature');
    let program;
    try {
      program = JSON.parse(new TextDecoder('utf-8', {fatal: true}).decode(bytes));
    } catch {
      return refuse('SchemaInvalid');
    }
    if (!AxialPortableDecisionV2.validate(program)) return refuse('SchemaInvalid');
    if (handles.size >= MAX_POLICIES && !handles.has(id)) return refuse('SchemaInvalid');
    handles.set(id, Object.freeze({id, version, digest, program}));
    return Object.freeze({ok: true, handle: handles.get(id)});
  }

  function evaluate(handle, facts, options) {
    if (!handle || revoked.has(handle.id)) {
      return Object.freeze({ok: false, allowed: false, outcome: 'refused',
        code: 'AXA-R001', reason: 'Revoked',
        policyId: handle && handle.id ? handle.id : null});
    }
    const verdict = AxialPortableDecisionV2.evaluate(handle.program, facts, options);
    return Object.freeze({...verdict, policyId: handle.id, policyVersion: handle.version});
  }

  function revoke(id) {
    if (typeof id !== 'string' || !id) return false;
    if (!revoked.has(id)) {
      revoked.add(id);
      if (revocationFile) fs.appendFileSync(revocationFile, id + '\n', 'utf8');
    }
    return true;
  }

  return Object.freeze({
    admit, evaluate, revoke,
    isRevoked: (id) => revoked.has(id),
    handleCount: () => handles.size,
  });
}

module.exports = {createLoader, signManifest, payloadFor, SCHEMA, DOMAIN};
