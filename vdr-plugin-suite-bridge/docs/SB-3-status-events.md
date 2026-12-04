# SB.3 Native VDR Status Events

SB.3 adds the first read-only observation path from VDR Core into the Suite
bridge. SB.8 adds explicit continuity and saturation semantics to those
diagnostic observations.

## Native integration

`SuiteBridgeStatusMonitor` derives from VDR's `cStatus` interface and observes:

- channel switches;
- recording start and stop notifications;
- replay start and stop notifications;
- timer changes.

The monitor is registered for the lifetime of the plugin object but ignores all
callbacks until `cPluginSuiteBridge::Start()` activates it. `Stop()` begins the
explicit stopping lifecycle phase and deactivates the monitor before completing
the transition to `stopped`.

## Data minimization

The bridge does not retain VDR object pointers, recording names, replay names or
file paths. Each accepted callback performs only the active-state check, one
bounded saturating atomic counter increment and a coalescing atomic dirty-bit
store. It then returns immediately.

Callback arguments are not serialized, logged, queued or forwarded. Diagnostic
logging and local-contract serialization happen only outside the VDR callback
path through activation, deactivation or explicit snapshot requests.

## Concurrency boundary

VDR may invoke status callbacks from different execution contexts. The observer
therefore uses only:

- one atomic active flag;
- one saturating atomic counter per event family;
- no queue;
- no lock;
- no allocation;
- no logging in the callback body;
- no worker thread.

## Continuity semantics

The counters are cumulative diagnostic observations within one immutable
`counter_epoch`.

- counters never wrap to zero;
- an unrepresentable event sets persistent overflow state for the epoch;
- a new plugin instance creates a new epoch and fresh counters;
- changed epoch requires a complete `SNAP` baseline;
- overflow disables further delta calculation for that epoch.

The counters are still not ordered event sequence numbers, domain events, audit
history or guaranteed counts of user-visible actions. One visible VDR action may
produce several native callbacks.

## Capability state

Capability schema version remains `1`.

`status-events` remains `available`. Snapshot and local-contract schemas are
version `2`. `mutations` remains `disabled`.

## PERF-E2E.3 notification handoff

The dirty bit is not a counter or event sequence. The existing VDR main-thread
hook transfers it to the local control dispatcher using a non-waiting try-lock,
retaining it on contention. Only the dispatcher sends the typed status hint;
its receiver wakes the existing observation owner for a full SNAP. Epoch,
saturation and counter authority remain in the original snapshot path.
