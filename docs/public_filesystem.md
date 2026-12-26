# File system — `public/core/IFileSystem.h`

`g_fileSystem` (implemented in `core/e2core/FileSystem.cpp`) is the only way engine code should
access files: it resolves paths through layered search locations and mounted packages.

```cpp
#include "core/IFileSystem.h"
```

## Search locations

The file system searches files through layered locations. Search flags (`ESearchPath`):

| Flag | Location |
|---|---|
| `SP_MOD` | Game directory (`DefaultGameDir`, e.g. `GameData`), additional search paths and mounted packages |
| `SP_DATA` | Engine data directory (`EngineDataDir`, e.g. `E2Base`) |
| `SP_ROOT` | Relative to the base path (working directory) |
| `SP_DIRECT` | Path used as is, base path ignored |
| `SP_IGNORE_PACKAGE` | Do not look into packages |

`searchFlags = -1` (default) means `SP_MOD | SP_DATA | SP_ROOT`, searched in this order; absolute
paths are always opened directly.

On POSIX every search path is scanned into a lower-case path table when it is added, so files are
found case-insensitively as on Windows. This includes write paths: game data and `-devAddon` addons
are content directories even though the application can write there. The table is not refreshed when
files change: files created after the path was added are found by their exact name, and writing an
existing file through the table uses the case it was scanned with.

## Files

```cpp
IFileStreamPtr file = g_fileSystem->Open("scripts/sounds.def", FS_OPEN_READ, SP_MOD);
if (!file)
	return false;

IFileStreamPtr out = g_fileSystem->Open("cfg/config.cfg", FS_OPEN_WRITE, SP_ROOT);
out->Print("bind %s %s\n", key, command);
```

- `Open(fileName, openFlags, searchFlags)` returns a ref-counted `IFileStreamPtr` (`FS_OPEN_READ`,
  `FS_OPEN_WRITE`, `FS_OPEN_APPEND`); `nullptr` if not found. The stream is closed when the last
  reference is released. See `IFileStream` in [framework_ds.md](framework_ds.md).
- `FileExist`, `FindFilePath` (full path of the first match), `FileRemove`, `FileCopy`, `Rename`.
- Directories: `DirExist`, `MakeDir`, `RemoveDir`.
- Paths: `GetBasePath`, `SetBasePath`, `GetCurrentGameDirectory`, `GetCurrentDataDirectory`,
  `GetAbsolutePath(search, name)`.
- `AddSearchPath(pathId, dir)` / `RemoveSearchPath(pathId)` — extra `SP_MOD` directories identified
  by an id (e.g. the localization path `$LOCALIZE$`).
- Deprecated: `GetFileBuffer` (returns a buffer to release with `PPFree`), `GetFileSize`,
  `GetFileCRC32` — use `Open` and the stream API in new code.

## Packages

- `AddPackage(name, searchPath, mountPath)` / `RemovePackage(name)` — mount a package (`.epk`,
  zip) as another layer of the given search path.
- `AddPackage(reader, searchPath)` / `RemovePackage(reader)` — add a package reader made by the
  application as a layer of the search path (the file system holds a reference while it is added).
  The reader must derive from `CBasePackageReader` (`shared/dpk/BasePackageFileReader.h`), for
  example files made in memory (the egfMan2 preview). Packages are looked up only for files missing
  in the directories of the search path; the reader gets the path relative to the base directory
  (`<search path dir>/<file>`, lowercase).
- `SetAccessKey(key)` — key for encrypted packages.
- `OpenPackage(name, searchFlags)` — open a package for direct reading without mounting it;
  returns `IPackFileReaderPtr` with `GetFileCount`, `FileExist`, `FindFileIndex`,
  `Open(name or index, flags)`.

## Searching

```cpp
CFileSystemFind fsFind("materials/*.mat", SP_MOD);
while (fsFind.Next())
{
	if (fsFind.IsDirectory())
		continue;
	Msg("%s\n", fsFind.GetPath());
}
```

`CFileSystemFind(wildcard, searchPaths, dirIndex)` iterates matching files and directories;
`GetPath()` returns the name of the current entry, `GetDirIndex()` the search path index it came
from.


## Source control

In tools and the editor the file system can keep written files under source control. Only
Perforce (`p4`) is supported; it runs the `p4` command line client found in `PATH`, in the
Perforce installation directory (`P4INSTROOT`, Windows) or set by `Executable`.
The provider interface is `ISourceControl` (`core/ISourceControl.h`), the implementation is in
`core/e2core/SourceControl.cpp` and `core/e2core/SourceControlP4.cpp`. `CFileSystem` creates the
provider and registers it as a core interface: `g_eqCore->GetInterface<ISourceControl>()` returns it
to tools that need more than the `IFileSystem` methods, `nullptr` when source control is not
configured for the application.

Source control exists only when `ENABLE_SOURCE_CONTROL` is defined (`core/IFileSystem.h`, not in
Profile and Retail builds). Without it the provider and the source control code of `CFileSystem`
are compiled out; the `IFileSystem` source control methods and `SourceControlScope` stay and do
nothing (`SC_STATUS_NONE`, `IsSourceControlEnabled` is false).

Source control commands use many temp strings (`EqStringRef::GetTempString`) while parsing `p4`
output; a temp string held across a source control call can be overwritten, keep such paths in
an `EqString`.

Configuration in `E2.CONFIG`:

```
FileSystem
{
	...
	UseSourceControl 	p4;					// provider name, selects the section below
}

SourceControl p4
{
	Applications "LevelEditor" "egfMan" "texcooker";	// optional, all applications when missing
	DefaultChangelistDesc	"+auto $APP_NAME$";	// pending changelist for written files
	AddNewFiles 1;							// optional, 'p4 add' new files (default 1)
	Executable "C:/Program Files/Perforce/p4.exe";	// optional, path to p4
	ConnectTimeout 5;						// optional, net.maxwait seconds of the connection check (default 5)
	CommandTimeout 15;						// optional, net.maxwait seconds of other commands (default 15)
}
```

- The provider is created in `Init` (`ISourceControl::Create`) when `UseSourceControl` is set and the application name is in
  `Applications`; `-nosourcecontrol` on the command line disables it. The `editorMode` argument of
  `Init` is not used for this.
- `p4` runs in the base directory, so the client, port and user come from `P4CONFIG`, `p4 set` or
  the environment. The connection is checked on the first write or `IsSourceControlEnabled`
  (`p4 info`, `p4 login -s` with `ConnectTimeout`); when the server is not reachable, the user is
  not logged in or a command loses the connection, a warning is printed and the provider goes
  offline (see [Online and offline](#online-and-offline)).
- Only files under the client root are handled. Files outside the client view or matched by
  `P4IGNORE` are written as usual.

| Operation | Perforce action |
|---|---|
| `Open` with `FS_OPEN_WRITE` / `FS_OPEN_APPEND`, file in depot | `p4 edit` before the file is opened |
| `Open` for writing creates a file | `p4 add` (or `p4 edit` if the file is in depot) |
| `FileCopy` | goes through `Open` |
| `FileRemove`, file in depot | `p4 delete`; a file opened for add is reverted and removed; inside a scope the file is removed at once and deleted when the scope ends |
| `Rename`, file in depot | `p4 edit` + `p4 move`; other files are renamed and added, directories are renamed without source control |
| `CheckoutSourceControlFiles`, file | `p4 edit`, for writers that do not use `Open` (`CDPKFileWriter::Begin`) |
| `CheckoutSourceControlFiles`, directory | `p4 fstat`, `p4 edit` and `p4 reopen` of `<dir>/...`: all depot files of the directory |
| `PrepareSourceControlFiles`, file list | `p4 -x - fstat`, `p4 -x - edit` of the synced files, `p4 -x - reopen` of the files opened in another changelist (inside a scope) |
| `AddSourceControlFile` | `p4 add` of a file created without `Open` (`p4 edit` if it is in depot) |

`CheckoutSourceControlFiles` (for a file) and `AddSourceControlFile` take an
`ESourceControlFileType`. With `SC_FILETYPE_BINARY` the file is added, checked out and reopened
with `-t binary`, which also retypes a depot file stored as text. Files written by `Open` use
`SC_FILETYPE_AUTO`: the depot file keeps its type and the server detects the type of a new file
by its contents, so it can take a binary file for text and convert its line endings on sync.
`CDPKFileWriter` passes `SC_FILETYPE_BINARY` for packages (`.epk`, `.shd`).

`IsSourceControlEnabled` connects on the first call and tells whether written files are handled
(online). `GetSourceControlStatus` returns the status without connecting.
`ISourceControl::IsDepotFile` tells whether the depot keeps the previous versions of a file (full
path): true when the provider is online and the file is synced or opened (edit or delete; a file
opened for add is not in the depot yet); false offline and outside the client root or view. It
connects on the first call and caches the state like a write (one `p4 fstat` per file, none in a
checked out directory). The level editor save backs up the level project when this is false for
its `level.ekv`.

A directory checked out with `CheckoutSourceControlFiles` keeps the states of all its depot files
in the cache, so writing files there does not query the server per file; a file missing in its
listing is treated as not in depot. Checking out the directory again refreshes the listing.

`PrepareSourceControlFiles` does the same for a list of files a batch is going to write (tools that
bake or convert many files: the egfMan2 impostor baker, TexCooker with material lists): the states
of all listed files are cached, files missing in the `fstat` output as not in depot, so creating or
writing them runs no per-file queries. Inside a scope the checked out files are reverted when the
scope ends if they did not change, and new files are added by the scope's `p4 -x - add`. Preparing
the files again refreshes their states.

Files are opened in a pending changelist with the `DefaultChangelistDesc` description
(`$APP_NAME$` is replaced with the application name). An existing pending changelist of the client
and user with the same description is reused, otherwise it is created on the first file.

`SourceControlScope` sends the files of the calling thread to another changelist while it exists.
Scopes nest; a file already opened in another changelist is moved to the scope changelist with
`p4 reopen`. A scope pushed with the description of the innermost scope of the thread is merged
into it and sends nothing when it ends:

```cpp
SourceControlScope scScope("+export %s", levelName.ToCString());
SaveLevelFiles(levelName);	// files go to the '+export <level>' changelist
```

Files created inside a scope are handled when the scope ends: their states are asked by one
`p4 -x - fstat`, the ones that are in the depot are opened by one `p4 -x - edit` and the new ones are
added by one `p4 -x - add` per file type, so a batch of new files runs no per-file queries. Outside a
scope each file is asked and added at once, inside a scope without `AddNewFiles` each file is asked.

Files removed inside a scope are removed from the disk at once (made writable first) and deleted by
one `p4 -x - revert -k` of the opened ones and one `p4 -x - delete` when the scope ends; a removed
file written again in the scope stays in the depot.
Checked out files written inside a scope are passed to one `p4 -x - revert -a` when the scope ends,
so files written without changes leave the changelist; outside a scope they stay opened. A
changelist left without files is not deleted. Work split across frames or jobs opens the scope again
in each part; the changelist is found by its description. To send all parts with one command each,
keep an outer scope with the same description open on the thread that runs the parts
(`PushSourceControlChangelist` before the first part, `PopSourceControlChangelist` after the last);
the level editor save does this.

File states are cached. `fs_sc_status` prints the provider state, `fs_sc_reset` drops the cache
after changes made in P4V or the command line (a read-only file is always queried again).

### Online and offline

`ESourceControlStatus` is `SC_STATUS_NONE` without a provider, `SC_STATUS_NOT_CONNECTED` until the
first connection, then `SC_STATUS_CONNECTING`, `SC_STATUS_ONLINE` or `SC_STATUS_OFFLINE`.

- A failure (no server within `ConnectTimeout` or `CommandTimeout`, no login, no client workspace,
  `p4` not found) sets the provider offline. Only the first failing command waits for the timeout,
  later writes run no commands.
- `SetSourceControlOnline(false)` goes offline without a failure; `SetSourceControlOnline(true)`
  drops the cached states and changelists, connects (blocking up to `ConnectTimeout`) and runs
  `p4 -x - reconcile` (`-e -d` without `AddNewFiles`) of the files written offline, grouped by the
  changelist description they were written with.
- While offline a written file that exists and is read-only is made writable, so the write does not
  fail, and every written, removed or renamed file under the client root is remembered for the
  reconcile. Files remembered at shutdown are reported with a warning.
- `SetSourceControlStatusCallback` receives every status change; `error` is the reason when the
  provider went offline because of a failure and `nullptr` otherwise. It is called on the thread
  that ran the command with the provider locked, so it must only store the state (the level editor
  opens a prompt on the next frame).

## Lua

`fileSystem` has the search path and package functions of `IFileSystem`, streams are not available.
`fileSystem:FindFullFilePath(name, searchFlags)` returns the path of an existing file from the drive root, or an
empty string when the file is not found or is in a package.

`KeyValues:SaveFile(name, searchFlags)` and `fileSystem:SaveTextFile(name, text, searchFlags)` write an existing file
where it is found, so a file of an addon stays in the addon. A new file goes to the search path as with `Open`. They return `false` when the file cannot be
written, for example when it is read-only.
