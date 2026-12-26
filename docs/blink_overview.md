# BLINK overview

BLINK (Blender link) is a live link of an engine application with Blender over the RPC layer
([network_rpc_overview.md](network_rpc_overview.md)). The engine application is the server, a
Blender addon is the client. The core has what every such link needs: the server with one client,
the handshake, the reconnect, the engine ↔ Blender coordinates, meshes, and the Blender menu with
the connection; the application adds its own protocols on top. The users are the level editor
of the game (`docs/blender_link_design.md` of the game repository) and egfMan2
([below](#egfman2-source-files-from-blender)).

Status: implemented. The Python side is checked by its tests and in background Blender against a
Python stand-in of the server; the C++ server is built into the level editor, not run against
Blender since it moved here from the editor. The egf protocol of egfMan2 was checked against an
eqrpc client, the egf mode of the level editor addon in background Blender against a Python
stand-in of egfMan2.

| File | Contents |
|---|---|
| `shared/blink/BlinkServer.*` | `CBlinkServer`: the RPC server on `127.0.0.1:<port>`, one client, `blink.Hello`, the application protocols |
| `shared/blink/BlinkMesh.*` | `BlinkMesh`: triangles with material batches, written as a KeyValues result and a payload |
| `shared/blink/BlinkStudio.*` | `BlinkMakeStudioMesh`: the `BlinkMesh` of an EGF model |
| `tools/python/blink/client.py` | `blink.Client`: the connection, `blink.Hello`, waiting and reconnect, the state for the UI (no bpy) |
| `tools/python/blink/coords.py` | Engine ↔ Blender coordinates of points, object transforms and meshes (no bpy) |
| `tools/python/blink/mesh.py` | `read_mesh`: the `blink.Mesh` of a `BlinkMesh` reply, in Blender coordinates; `write_mesh`: the params and payload of a `blink.Mesh` for `BlinkMesh::Read`; `merge_meshes` (numpy) |
| `tools/python/blink/egf.py` | `blink.egf.EgfLink`: the egf protocol of egfMan2 on a `blink.Client`, the open script (`Script`), sending source files (no bpy) |
| `tools/python/blink/esm.py` | The binary ESM2 / ESX2 / ESA2 sources of the EGF tools: `write_esm` / `read_esm` (and ESX, ESA) of `esm.Model`, `esm.ShapeData`, `esm.Animation` (numpy, no coordinates converted); the layout is in [tools_overview.md](tools_overview.md) |
| `tools/python/blink/rpc.py` | The `eqrpc` import: a top-level package here, a sibling package inside an addon |
| `tools/python/blink/blender/` | The Blender part (bpy): `Addon` (preferences, Connect / Disconnect, the menu and the panel, the timer, auto-connect), `mesh.build_mesh`, `mesh.read_bpy_mesh`, `mesh.geometry_hash`, `mesh.box_mesh` |
| `tools/python/blink/blender/egf.py` | Send to egfMan2: `make_send_classes` (a file per selected mesh and per checked action of a selected armature, the extension by the object kind), `source_files` (the ESM / ESX / ESA of an object), `draw_status`, `draw_commands` (bpy) |
| `tools/python/blink/blender/esm.py` | `model_from_object`, `animation_from_action`: the `blink.esm` data of Blender objects and actions as the FBX loader makes it from a Blender FBX export (bpy, numpy) |
| `tools/python/blink/tests/` | unittest tests: the coordinates, the meshes, the ESM sources, the client against a Python server |

The C++ files are `blinkLib` (uses `networkLib`).

## Layers

```
application protocols (the level editor: session, defs, objects, ...)
        │
CBlinkServer ── blink.Client ── blink.blender.Addon (menu, preferences, auto-connect)
        │
RPCEndpoint / RPCProtocol (eqrpc in Python)
        │
CNetTransportTCP on 127.0.0.1
```

## Server

```cpp
CBlinkServer server{ "LevelEditor", "1" };	// the app name and version of the Hello reply
server.AddProtocol(session);				// before Start, the protocols live while it runs
server.SetClientCallback([](bool connected) { ... });
server.Start(BLINK_DEFAULT_PORT);			// 127.0.0.1:27100, false when the port is busy
server.Update();							// main thread, every frame: methods and callbacks run here
server.Stop();
```

- One client: a second connection is closed after the endpoint update.
- `GetState`: `BLINK_SERVER_STOPPED`, `BLINK_SERVER_FAILED` (the port could not be listened on),
  `BLINK_SERVER_LISTENING`, `BLINK_SERVER_CONNECTED`. `GetClient` is the connection for
  `RemoteCall` / `RemoteNotify` of the application protocols.
- The client callback runs from `Update` when the client connects and disconnects, and from `Stop`
  when a client was connected (the endpoint is destroyed without its callbacks). It is not called
  from the destructor.
- `Start` and `Stop` create and destroy the endpoint; the protocols are added to each new one, so a
  restart (another port) keeps them.

## Handshake: blink.Hello

| Method | Direction | Contents |
|---|---|---|
| `blink.Hello` | client → server | `client`, `clientVersion` (the addon), `host`, `hostVersion` (Blender) → `app`, `appVersion` |

The client calls it right after connect; the protocol list and versions go through `rpc.Hello` of
the endpoint. The server logs the names and keeps them (`GetClientName`, `GetHostVersion`, ...).
After the reply the client is `Connected` and the application starts its sync.

## Meshes

`BlinkMesh` holds engine coordinates: `positions`, `normals`, `texcoords`, `indices` (triangles),
`colors` (empty or a `TVec4D<ubyte>` per vertex; the application gives them a meaning) and batches;
`BeginBatch(material)` starts a batch at the current index count. `Write(out, payload)` adds a
`batch` section per batch (`material`, `firstIndex`, `indexCount`) to the result and writes the five
arrays to the payload with `IFileStream::WriteObj` (an int count and the items each).
`Read(params, payload, error)` takes a mesh sent by Blender and checks it before the application
uses it: every array count against the bytes left (no allocation from a bad count), the vertex arrays
of one size, the indices in range and a multiple of 3, the batches following each other over all
the indices. A payload without the colors array has none.

`BlinkMakeStudioMesh(studio, materials, bodyGroupFlags, lod, mesh)` adds an EGF model (the
`studioHdr_t` of a loaded `CEqStudioGeom`) to a mesh: the meshes of the body groups in
`bodyGroupFlags` at `lod` (a missing LOD falls back to a lower one, as the renderer does) in the bind
pose and model space, a batch per EGF mesh, the strips as triangles without the degenerate ones, zero
normals for a mesh without them (Blender computes those). The batch material is the name of
`materials[materialIndex]` (`CEqStudioGeom::GetMaterials` of a skin), else the material name stored in
the EGF; no colors. The bones and the weights are not sent yet.

`blink.read_mesh(result, payload)` reads it into a `blink.Mesh` in Blender coordinates (numpy
views, `coords.mesh_to_blender`); `blink.blender.mesh.build_mesh(bpy_mesh, mesh, on_material_created,
weld_distance, quads)` fills a Blender mesh: a material slot per material name, the UV map, the
custom normals. The engine vertices are split where the UVs or normals change; `build_mesh` welds the
vertices at one position (`WELD_DISTANCE`, 0.1 mm), keeps the UVs and normals per face corner and
drops the triangles that become degenerate, so the mesh is connected for editing and looks the same.
`quads` joins the flat triangle pairs of one material with matching UVs into quads
(`bmesh.ops.join_triangles`, the custom normals are kept). The colors are the `Color` byte color
corner attribute (the raw bytes as its sRGB values), so they can be painted. `build_mesh`
returns the `geometry_hash` of what was built (positions, faces, materials, UVs, corner normals,
colors); the application keeps it outside the mesh, because Blender undo restores the mesh
with its properties, and compares it with `geometry_hash(mesh)` to tell whether the mesh was edited.
A mesh in Edit Mode has its UVs and attributes in the edit mesh (`update_from_editmode` does not
bring the UVs back), so `geometry_hash` and `read_bpy_mesh` raise `ValueError` for it: leave Edit
Mode first.

Back to the application: `read_bpy_mesh(bpy_mesh, matrix=None)` triangulates the mesh (loop
triangles), splits a vertex per face corner where the material, the UV, the normal or the
color differ, orders the triangles by material (a batch each, the name from `eq_material` of
the slot material, else its Blender name) and moves the vertices by `matrix` (an object
`matrix_world`; a mirroring matrix reverses the winding). `blink.write_mesh(mesh)` converts it to
engine coordinates and gives the `batch` params and the payload; `blink.merge_meshes(meshes)` joins
several (a batch per material name).

`blink.blender.mesh.material(name, on_created)` is the Blender material of an engine material,
found by the full name in the `eq_material` property: Blender names are limited to 63 bytes and get
`.001` when taken, so a lookup by name could mix two engine materials or copy one. `on_created`
fills a new one, `fill_material(material, texture_path)` makes a Principled BSDF with
the texture (`images.load(check_existing=True)`: one image per file; the image alpha mode is None,
the engine textures keep other data in the alpha). `show_object_colors()` turns
the Solid shading of the 3D views to the Object color type, for applications that color objects by
`obj.color`.

## Coordinates

The protocols use engine coordinates; only the Blender side converts (`blink.coords`). The engine
is Y up and left handed, Blender is Z up and right handed, 1 unit is 1 m: Blender `(x, y, z)` is
engine `(-x, z, -y)`. The conversion is a reflection, so the triangle winding is reversed and the
texture V is `1 - v`. An object rotation is sent as the images of the engine unit axes (`axisX`,
`axisY`, `axisZ`), so there is no Euler order to agree on; `object_to_blender` and
`object_to_engine` convert a transform (with an optional placement offset) to the rows of the
Blender world matrix and back, dropping the scale.

## Python client

```python
class AppLink(blink.Client):
    def create_protocols(self):     # new protocols for each connection attempt
        return [Protocol("session")]
    def on_ready(self): ...         # blink.Hello is answered
    def on_closed(self): ...        # the endpoint is closed (disconnect, reconnect)
    def on_update(self): ...        # from update while connected and not waiting

link = AppLink("My addon", "0.1", "Blender", bpy.app.version_string, server_title="the editor")
link.connect("127.0.0.1:27100", reconnect_interval=5.0)
link.update()                       # main thread
```

- States: `Disconnected`, `Connecting`, `Waiting` (for the server), `Connected`, `Failed`.
  `status_text` gives the shown text ("Waiting for the editor"); an application shows its own
  sync states by overriding it. `ui_state` is what the UI shows; the timer redraws when it
  changes.
- When `blink.Hello` fails because nothing listens, or the server closes the link (it quit or was
  restarted), the client is `Waiting` and opens a new endpoint every `reconnect_interval` seconds
  until `disconnect`. The waiting endpoint is closed by the next attempt, not in the endpoint
  callback that noticed the loss.
- `report_error(what, error)` logs and shows a failed call, except the failures of a lost link;
  `fail` also sets `Failed`.

## Blender part

`blink.blender.Addon(package, client, ns, title="BLINK", draw_status=None, draw_commands=None,
props=None, classes=())` makes the bpy classes of one addon (`props`: the preferences of the
application, `{name: bpy property}`, shown after the BLINK ones in the preferences and the menu); the addon calls its `register` / `unregister`.
`ns` is the lowercase operator prefix, unique per addon (`leveleditor_blink`), so several BLINK
addons can be enabled together.

- Preferences (of `package`): Server host, Server port (`BLINK_DEFAULT_PORT` by default),
  Auto-connect (on), Reconnect interval (s) (5).
- Operators `<ns>.connect` (from the menu it asks for the host and the port) and `<ns>.disconnect`.
- The top bar menu after Help, titled `<title>: <state>`, and the View3D sidebar panel `<title>`:
  the state, the server address, the lines of `draw_status`, the last error, Connect... or
  Disconnect, the commands of `draw_commands`, then Auto-connect and Reconnect interval.
- A timer (30 ms) calls `client.update` and redraws the TOPBAR and VIEW_3D areas when `ui_state`
  changes; it stops when the client is not active.
- Auto-connect connects after register, after a file is opened (`load_post`) and when it is
  switched on; `load_pre` disconnects (what the link made is gone with the old file). Disconnect
  stops the link until the next start, file or Connect. Background Blender (`-b`) never connects
  by itself.

## EGF sources from Blender

`blink.blender.esm` builds the data that `ReadESM` / `ReadESX` / `ReadESA` give the EGF tools
(`DSModel`, `DSShapeData`, `DSAnimData`, [tools_overview.md](tools_overview.md)) straight from the
Blender scene, the way the FBX loader builds it from a file of the Blender FBX exporter with the
axes the EGF sources are exported with (forward Z, up Y). A model compiled from either source is
the same.

```python
from blink import esm
from blink.blender import esm as besm

model, shapes = besm.model_from_object(obj)				# esm.Model, esm.ShapeData or None
anim = besm.animation_from_action(armature, action)		# esm.Animation
data = esm.write_esm(model)
```

- Coordinates: Blender `(x, y, z)` is `(-x, z, y)` (`AXES`, the FBX space of the export, not the
  engine space of `blink.coords`); the meshes are in world space. The export has CoordAxisSign -1,
  so the loader mirrors X: the mesh coordinates before the object transform (`MIRROR`, the
  triangles reversed), the bone and animation transforms after (`mirror_bone`: position X, angles
  Y and Z negated).
- `model_from_object`: the mesh without the Armature modifiers and with the shape keys at the basis
  (both restored after), triangulated (loop triangles), an `esm.ModelMesh` per material with a
  vertex per triangle corner (UV, normal and the first color attribute per corner, V is `1 - v`);
  `vertex_ids` are the Blender vertex indices, which the shape keys refer to.
- The bones are the armature bones in their order, a bone relative to its parent and a root bone
  in world space; the angles are `maEulerMatrixXYZ` of the engine matrix (`euler_xyz`).
- The weights are the bone vertex groups balanced like `SortAndBalanceBones`
  (`balance_weights`: 4 at most, the ones under 0.05 dropped, the sum is 1).
- A shape key is the vertices whose position or normal differs from its relative key, with the
  differences.
- `animation_from_action`: a bone frame is its pose relative to the rest pose; the motion of the
  armature object relative to its current transform goes to the root bones. The frames are sampled
  like the loader resamples an FBX take (`max(round(duration), 2)` samples spread over the range)
  or `num_frames` of them; the action and the scene frame are restored.

Checked in background Blender against the FBX loader on a synthetic scene and a pedestrian model:
the bones, positions, normals, colors, weights and shape key normals match (1e-6); the frames at the
range ends match, between them the FBX ones differ up to 0.01 rad, the linear interpolation of the
simplified FBX curves. The triangles of an n-gon may differ (Blender loop triangles, the FBX
loader fans).

## egfMan2: source files from Blender

egfMan2 (`tools/egfMan2/egfman2_blink.*`, `CEGFManBlink`) is a BLINK server with the `egf`
protocol: Blender sends the EGF sources of the script open in egfMan2 as if it exported them, in
the binary formats of [EGF sources from Blender](#egf-sources-from-blender). egfMan2 keeps them in
memory, previews the script with them and writes them with the script on Save
([tools_overview.md](tools_overview.md#egfman2--model-viewer-toolsegfman2)). The server starts with
the viewer when `egfman_blink` is on (default) on `127.0.0.1:<egfman_blinkPort>` (27100, the level
editor default: one Blender connection goes to the one that listens, the other shows the port
busy); the BLINK menu and the status bar item show its state and set both.

| Method | Direction | Contents |
|---|---|---|
| `egf.GetScript` | client → server | → `open`; with a script: `file` (absolute), `motion`, `base`, `model` (the EGF game path), `sourceDir` (absolute: the script directory with `source_path`), a `source "<file>"` section with `received` per source file the script references (relative to `sourceDir`) |
| `egf.SetSource` | client → server | `file` (relative to `sourceDir`, `.esm`, `.esx` or `.esa`) and the file in the payload → `path` (absolute); error 1: no script is open, 2: the name or the data can't be used |
| `egf.ScriptChanged` | server → client | notify: another script is open, the script is closed or its received files are saved; the client asks `GetScript` again |

- The source files of `GetScript` are what the compiler loads: the FBX sources and the model files
  of a model script; the FBX source of a motion script, else the ESA files of its animations and of
  the sequence animations that are not script animations, as `FindESAFile` finds them through the
  received files (`anims/<name>.esa`, where the exporter writes, when there is no file).
- `SetSource` reads the payload with `ReadESM` / `ReadESX` / `ReadESA` before it is kept, the text
  formats are not accepted. A file may be one the script does not reference yet (a model before the
  script names it); sending a file again replaces it. The reply comes before the preview is
  compiled.
- An `.esx` references its model by name: send the model too when it changed.

The client is `blink.egf.EgfLink` on the `blink.Client` of an addon: it adds the `egf` protocol to
`create_protocols`, is `active` when the `blink.Hello` reply names `app` "egfMan2", asks
`GetScript` on `start()` (from `on_ready`), after `ScriptChanged` and after the last file of
`send(files)`. The Blender part, `blink.blender.egf`, makes the `<ns>.egf_send` operator (Send to
egfMan2): every selected mesh as its own file, the extension by the kind of the object
(`file_extension`): a mesh as `<name>.esm`, a mesh with shape keys as `<name>.esx` with its model
`<name>.esm` (the basis is the model, the ESX has the other shape keys); every checked action of a
selected armature as `<name>.esa`. The actions of an armature are those with F-curves of its bones
(`armature_actions`, the current one first and checked); an action of another object is sampled
in its first suitable slot, the action and slot of the armature are restored. The dialog has a
file name per mesh and per action without the extension (a typed `.esm`, `.esx` or `.esa` is
dropped), relative to `sourceDir`: of the last file of the mesh or the action (`eq_egf_source`),
else of the script source of its kind named as it, else (a mesh, one object) of the first script
source of its kind, else the name (an action: `anims/<action>`). All files are made before
anything is sent; two items can't be sent as one file. The level editor addon of the game is the client of both:
one connection, the mode chosen by `app` (`docs/blender_link_design.md` of the game repository).

## Packaging

A Blender extension cannot import packages outside itself, so an addon build copies
`tools/python/eqrpc` and `tools/python/blink` (without `tests`) into the addon package; `blink.rpc`
imports eqrpc relatively there and as a top-level package in this repository. The level editor
addon of the game does it in its `build_addon.py`.

## Tests

```
cd tools/python
python -m unittest discover -s blink/tests -t .
```

The client tests run a Python server with `blink.Hello` on 127.0.0.1: the handshake, waiting for
a server that is not running yet, the reconnect after the server restarts. The mesh tests
(coordinates, `write_mesh` / `read_mesh`, `merge_meshes`) and the ESM tests (`blink.esm` round trips,
the weights layout, a skipped unknown lump) need numpy and are skipped without it.
CI runs them after the eqrpc tests. `BlinkMesh::Write` / `Read`, the rejected meshes and `BlinkMakeStudioMesh` (a strip and a triangle list built in memory) are checked by
`BLINK_MESH_TESTS` of `network_tests` (it links `blinkLib`).
