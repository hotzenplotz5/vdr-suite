(function(global) {
  'use strict';
  // Human Browser Session only. Paired Device credentials are never read,
  // exposed to the admin view or used for administrative mutations.
  let client = null;
  function publicClient() {
    if (!client) {
      const factory = global.VdrSuitePublicV1Client;
      if (!factory || typeof factory.createClient !== 'function')
        throw new Error('Public-v1 client is unavailable');
      client = factory.createClient({
        baseUrl: global.location && global.location.origin || '',
        credentials: 'same-origin'
      });
    }
    return client;
  }
  function sessionHeaders() {
    const owner = global.VdrSuiteBrowserSession;
    const source = owner && typeof owner.csrfHeaders === 'function'
      ? owner.csrfHeaders() : null;
    return source && typeof source === 'object'
      ? Object.assign({}, source) : {};
  }
  function restore(action) {
    const owner = global.VdrSuiteBrowserSession;
    const ready = owner && typeof owner.restore === 'function'
      ? owner.restore() : null;
    return Promise.resolve(ready).then(action);
  }
  // Browser Human-Admin only; never a TV bootstrap token.
  function listPendingPairings(cursor) {
    return publicClient().listDevicePairingsForAdmin({
      query: Object.assign({limit: 25, sort: 'pairingRequestId', order: 'asc'},
        cursor ? {cursor: cursor} : {}),
      credentials: 'same-origin', cache: 'no-store'
    });
  }
  function loadPendingPairing(pairingRequestId) {
    if (typeof pairingRequestId !== 'string' ||
        !/^dpr_[0-9a-f]{32}$/.test(pairingRequestId))
      return Promise.reject(new Error('Invalid pairing request ID'));
    return restore(function() {
      return publicClient().getDevicePairingForAdmin({
        pairingRequestId: pairingRequestId,
        credentials: 'same-origin', cache: 'no-store'
      });
    });
  }
  function decidePairing(pairingRequestId, etag, decision) {
    if (typeof pairingRequestId !== 'string' ||
        !/^dpr_[0-9a-f]{32}$/.test(pairingRequestId) ||
        typeof etag !== 'string' || !/^"[^"]{1,256}"$/.test(etag) ||
        (decision !== 'approve' && decision !== 'reject'))
      return Promise.reject(new Error('Invalid pairing decision or ETag'));
    return restore(function() {
      return publicClient().decideDevicePairingForAdmin({
        pairingRequestId: pairingRequestId, ifMatch: etag,
        decision: decision, headers: sessionHeaders(),
        credentials: 'same-origin', cache: 'no-store'
      });
    });
  }
  function listDevices(cursor) {
    return publicClient().getDevices({
      query: Object.assign({limit: 25},
        cursor ? {cursor: cursor} : {}),
      credentials: 'same-origin', cache: 'no-store'
    });
  }
  function loadDevice(deviceId) {
    return publicClient().getDeviceGrants({
      deviceId: deviceId, credentials: 'same-origin', cache: 'no-store'
    });
  }
  function loadLifecycle(deviceId) {
    if (!/^[A-Za-z0-9_-]{1,128}$/.test(deviceId || ''))
      return Promise.reject(new Error('Invalid Device ID'));
    return restore(function() {
      return publicClient().getDeviceLifecycle({
        deviceId: deviceId, credentials: 'same-origin', cache: 'no-store'
      });
    });
  }
  function revokeDevice(deviceId, etag) {
    if (!/^[A-Za-z0-9_-]{1,128}$/.test(deviceId || '') ||
        typeof etag !== 'string' || !/^"[^"]{1,256}"$/.test(etag))
      return Promise.reject(new Error('Invalid Device ID or lifecycle ETag'));
    return restore(function() {
      return publicClient().revokeDevice({
        deviceId: deviceId, ifMatch: etag, headers: sessionHeaders(),
        credentials: 'same-origin', cache: 'no-store'
      });
    });
  }
  function setGrant(deviceId, etag, permission, backendId, active) {
    // Server Device-grant admission requires a concrete backend for every
    // Timer and SearchTimer mutation permission, not only for CREATE.
    const concreteBackendRequired = [
      'recordings.edit',
      'timers.create', 'timers.modify', 'timers.delete',
      'searchtimers.create', 'searchtimers.modify',
      'searchtimers.execute', 'searchtimers.delete'
    ].includes(permission);
    if (typeof etag !== 'string' || !etag ||
        !/^[A-Za-z0-9_-]{1,128}$/.test(deviceId) ||
        typeof permission !== 'string' ||
        typeof backendId !== 'string' ||
        typeof active !== 'boolean' ||
        (concreteBackendRequired &&
          (backendId === '*' || backendId === '.' || backendId === '..' ||
            !/^[A-Za-z0-9_.-]{1,128}$/.test(backendId)))) {
      return Promise.reject(new Error('Unsafe Device Grant mutation'));
    }
    return restore(function() {
      return publicClient().setDeviceGrant({
        deviceId: deviceId, ifMatch: etag,
        permission: permission, backendId: backendId, active: active,
        headers: sessionHeaders(), credentials: 'same-origin', cache: 'no-store'
      });
    });
  }
  function loadPlaybackAccount(deviceId) {
    return publicClient().getDevicePlaybackAccount({
      deviceId: deviceId, credentials: 'same-origin', cache: 'no-store'
    });
  }
  function setPlaybackAccount(deviceId, accountId, expectedRevision) {
    return restore(function() {
      return publicClient().setDevicePlaybackAccount({
        deviceId: deviceId, accountId: accountId, expectedRevision: expectedRevision,
        headers: sessionHeaders(), credentials: 'same-origin', cache: 'no-store'
      });
    });
  }
  // Existing secret-free, paginated Human Account collection; no second account store.
  async function listPlaybackAccounts() {
    const accounts = [], seen = new Set();
    let cursor = '';
    do {
      const result = await publicClient().getAccounts({
        query: Object.assign({limit: 25, sort: 'accountId', order: 'asc'},
          cursor ? {cursor: cursor} : {}),
        credentials: 'same-origin', cache: 'no-store'
      });
      if (!result || !Array.isArray(result.items) || !result.page ||
          typeof result.page.hasMore !== 'boolean')
        throw new Error('Invalid Account collection');
      for (const account of result.items) {
        if (!account || !/^[A-Za-z0-9._-]{1,128}$/.test(account.accountId || '') ||
            typeof account.displayName !== 'string' || typeof account.active !== 'boolean')
          throw new Error('Invalid Account item');
        accounts.push(account);
      }
      cursor = result.page.hasMore ? result.page.nextCursor : '';
      if (result.page.hasMore &&
          (typeof cursor !== 'string' || !cursor || seen.has(cursor)))
        throw new Error('Invalid Account cursor');
      seen.add(cursor);
    } while (cursor);
    return accounts;
  }
  // Same authoritative binding endpoints for the reverse Account view.
  async function listPlaybackDevices() {
    const devices = [], seen = new Set();
    let cursor = '';
    do {
      const result = await listDevices(cursor);
      if (!result || !Array.isArray(result.items) || !result.page)
        throw new Error('Invalid Device collection');
      for (const device of result.items) {
        if (device && device.active && !device.revoked) devices.push(device);
      }
      cursor = result.page.hasMore ? result.page.nextCursor : '';
      if (result.page.hasMore && (typeof cursor !== 'string' || !cursor || seen.has(cursor)))
        throw new Error('Invalid Device cursor');
      seen.add(cursor);
    } while (cursor);
    return Promise.all(devices.map(async function(device) {
      try {
        const binding = await loadPlaybackAccount(device.deviceId);
        if (!binding || binding.deviceId !== device.deviceId ||
            !Number.isSafeInteger(binding.revision) || binding.revision < 0 ||
            !(binding.accountId === null || typeof binding.accountId === 'string'))
          throw new Error('Invalid playback binding');
        return {device, binding};
      } catch (error) {
        return {device, binding: null};
      }
    }));
  }
  function listBackends() {
    return publicClient().getBackends({
      query: {limit: 100, sort: 'backendId', order: 'asc'},
      credentials: 'same-origin', cache: 'no-store'
    }).then(function(result) {
      return result && Array.isArray(result.items) ? result.items : [];
    });
  }
  global.VdrSuiteDeviceAdminClientApi = Object.freeze({
    listPendingPairings: listPendingPairings,
    loadPendingPairing: loadPendingPairing,
    decidePairing: decidePairing,
    listDevices: listDevices,
    loadDevice: loadDevice,
    loadLifecycle: loadLifecycle,
    revokeDevice: revokeDevice,
    listBackends: listBackends,
    loadPlaybackAccount: loadPlaybackAccount,
    setPlaybackAccount: setPlaybackAccount,
    listPlaybackAccounts: listPlaybackAccounts,
    listPlaybackDevices: listPlaybackDevices,
    setGrant: setGrant,
    resetForTests: function() { client = null; }
  });
})(window);
