# FO4VR Shadow D3D11 Command Recording and CPU Scaling

**Status:** device, context, dormant deferred-context constructor, and shadow
submission ownership recovered; runtime driver capability and command-list cost
pending

## Result

FO4VR creates a normal multithread-capable D3D11 device and owns a helper that
can create an `ID3D11DeviceContext` deferred context. The recovered shadow path
does not use that helper. Queued shadow rendering explicitly selects the
immediate context and one render-submission thread drains all map callables.

Deferred contexts are therefore a possible future CPU submission optimization,
not an existing source of shadow parallelism. They can parallelize driver-side
command recording. They do not make D3D11 execute several shadow maps
simultaneously on the GPU, and they do not remove draw calls.

The lowest-risk scaling order remains:

1. parallel CPU visibility, classification, and packet construction;
2. fewer final draw ranges through exact culling and compatible batching;
3. only then benchmark per-map deferred command recording and ordered command
   list execution.

## Authoritative D3D11 method offsets

The local Windows SDK `ID3D11DeviceContext` declaration gives these exact
vtable indices and byte offsets:

| Index | Offset | Method |
|---:|---:|---|
| 12 | `+0x60` | `DrawIndexed` |
| 13 | `+0x68` | `Draw` |
| 20 | `+0xA0` | `DrawIndexedInstanced` |
| 21 | `+0xA8` | `DrawInstanced` |
| 53 | `+0x1A8` | `ClearDepthStencilView` |
| 58 | `+0x1D0` | `ExecuteCommandList` |
| 60 | `+0x1E0` | `HSSetShader` |
| 62 | `+0x1F0` | `HSSetConstantBuffers` |
| 114 | `+0x390` | `FinishCommandList` |

This corrects an earlier research label that assigned `HSSetShader` and
`HSSetConstantBuffers` to `+0x1A8/+0x1B8`. Those labels were invalid.

## Device and immediate-context ownership

VR device initialization `0x141D9BC60` calls
`D3D11CreateDeviceAndSwapChain` with device flags zero. In particular, it does
not request `D3D11_CREATE_DEVICE_SINGLETHREADED`.

It stores the returned immediate context at:

- renderer context source `0x1460F3D08`;
- active D3D context `0x146235AB0`;
- adjacent context alias `0x146235AB8`.

The function queries two interfaces:

- GUID `77db970f-6276-48ba-ba28-070143b4392c` is `IDXGIDevice1`; its
  `+0x60` call sets maximum frame latency to one. It is not an
  `ID3D10Multithread::SetMultithreadProtected` call.
- GUID `bb2c6faa-b5fb-4082-8e6b-388b8cfa90e1` is
  `ID3D11DeviceContext1`, retained beside the base immediate context.

Flat initialization `0x141D17460` also creates the D3D11 device with flags
zero and stores one immediate context. The high-level immediate-context model
is shared.

## Dormant deferred-context constructor

VR helper `0x141D99200`:

1. allocates a `0x2FA0`-byte renderer-state object;
2. constructs the normal renderer state mirror through `0x141D8BD00`;
3. if its boolean argument is nonzero, calls
   `ID3D11Device::CreateDeferredContext` at device vtable `+0xD8` and stores
   the returned context at the start of the state object;
4. initializes resource and state caches through `0x141D9CCF0` and
   `0x141D9C820`.

No ordinary code xref to `0x141D99200` was recovered. Its current references
are metadata/data references. A static scan of the 946 recovered VR renderer
functions in `0x141D80000..0x141DC5000` found this one
`CreateDeferredContext` call and no verified renderer call to
`ExecuteCommandList` or `FinishCommandList`.

This does not prove that no external component can call the helper. It does
prove that the recovered stock shadow renderer has no command-list lifecycle
at its mapped preparation and submission boundaries.

## Active renderer-state switch is globally mutable

Context switch helper `0x141D993D0` writes global active renderer-state
pointer `0x146235AC8` and global active D3D context `0x146235AB0`. If the
supplied renderer state has a context at offset zero, that context becomes
active; otherwise the function selects the immediate context.

The recovered direct callers select the immediate context by passing null.
Most importantly, `RenderSubmissionThread::vfunction2` at `0x1428BB990`
does this immediately before it drains renderer callables through
`0x1428C97F0`.

The two active pointers are process globals, not thread-local state. Calling
the stock context switch concurrently from several shadow workers would race
even if every worker owned a separate D3D deferred context. A production
command-list design must use explicit per-worker renderer-state parameters or
convert the required active state to proven TLS. It must not patch the global
pointer back and forth concurrently.

## What deferred contexts could improve

D3D11 deferred contexts record API commands on worker threads. The immediate
owner later executes each completed command list in deterministic order. This
can move driver validation, state translation, and command construction away
from the serial submission thread when:

- each map has enough draws to amortize command-list creation and execution;
- worker contexts retain complete independent state mirrors;
- all required constant and dynamic data exists before recording;
- resources are not mapped or mutated through incompatible paths;
- command lists are large enough to avoid increasing driver overhead.

The likely candidates are independent local/focus maps and complete
directional cascade entries. The command lists must still execute in the stock
map order unless resource and consumer independence is separately proved.

The approach cannot improve:

- serial scene traversal before packets exist;
- per-object caster admission and pass generation;
- final GPU raster cost;
- the number of draw calls;
- shared-map clear/copy bandwidth;
- a GPU bottleneck after the CPU becomes fast enough.

It can help a 32-thread CPU feed the immediate owner and RTX 4090 more
consistently after earlier CPU stages are widened.

## Required per-worker ownership

One worker recording context needs:

- one `ID3D11DeviceContext` deferred context;
- one complete `0x2FA0`-compatible renderer state mirror or a smaller proven
  shadow-only equivalent;
- private state-difference caches;
- private transient constant/dynamic-buffer ranges;
- one bounded command-list output slot;
- explicit frame, light, map, target, slice, viewport, and generation IDs;
- deterministic cleanup on failure, device reset, and shutdown.

No deferred context is shared between workers. The engine's global active
state is not used while recording.

## Resource and state hazards

The following conditions reject or fall back from deferred recording:

- two maps write the same target slice or overlapping atlas rectangle;
- one command list reads a resource another list has not finished producing;
- a clear, `0xF -> 0xE` directional copy, or temporal target swap changes the
  required order;
- dynamic-buffer allocation assumes immediate-context ordering;
- Map/Unmap mode is not valid for the deferred context;
- a third-party hook relies on immediate-context call timing;
- renderer state is inherited instead of fully established in the command
  list;
- device generation, target allocation, or shader generation changes while a
  list is in flight.

Use `FinishCommandList(FALSE, ...)` only after the shadow recording path has
explicitly established every required state. Execute through the existing
submission owner with a chosen restore policy whose state-cache effects are
fully mirrored. Do not assume `FALSE` is automatically faster or safe.

## Driver capability and measurement gate

Before enabling command-list recording, query `D3D11_FEATURE_THREADING` and
record:

- `DriverConcurrentCreates`;
- `DriverCommandLists`.

Then benchmark at least these modes:

1. stock immediate submission;
2. parallel CPU packet construction with stock immediate submission;
3. one deferred context per worker and one command list per map;
4. one deferred context per worker with several small maps grouped into one
   ordered list where resource independence permits it.

Required measurements:

- record time per worker and map;
- `FinishCommandList` time;
- immediate `ExecuteCommandList` time;
- command-list count and draws per list;
- render-thread idle/busy time;
- full CPU frame time and critical path;
- GPU time and bubbles;
- driver thread utilization;
- constant/dynamic upload bytes;
- device-reset and failure fallback correctness.

The feature is accepted only when complete caster/pass/draw order and final
shadow output match stock, with no new eye mismatch, flicker, stale map, or
frame-latency regression.

## Verdicts

| Claim | Verdict |
|---|---|
| FO4VR creates the D3D11 device with the single-threaded flag | `DISPUTE` |
| FO4VR has a helper capable of creating a deferred context | `CONFIRMED` |
| The recovered stock shadow path records deferred command lists | `DISPUTE` |
| Shadow callables select the immediate context before submission | `CONFIRMED` |
| Stock active renderer state can be switched concurrently | `DISPUTE`; globals race |
| Deferred contexts can parallelize GPU execution | `DISPUTE`; recording only |
| Deferred contexts can reduce serial driver-side CPU cost | `DESIGN`, benchmark required |
| CPU packet widening should precede command-list conversion | `DESIGN`, lowest risk |

