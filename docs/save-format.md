# Save format

The game saves by snapshotting the Squirrel VM, so OpenMware does the same (`src/script/vm_snapshot.cpp`).

Natives implemented: `CreateReferenceTable`, `ClearReferenceTable`, `SerializeRootTable(nut, recreateCb, resetCb)`,
`DeserializeRootTable(nut, recreateCb, resetCb, errorCb)` (0 ok, -1 bad data -> error script, -2 fatal -> reboot).

- Everything reachable from the root table is walked (tables, arrays, closures with their prototypes, classes,
  instances, generators and suspended threads with call stacks and exception traps). Entries in the ignore array
  (processes, backlog, read-file state ...) are skipped.
- Instances of script classes are written with the script's own `InstanceRecreateSaveCallback` payload (a type name
  plus data, written into the same stream, length-prefixed so the reader can resynchronise). On load the recreate
  callback builds the object; `InstanceResetLoadCallback` is run afterwards to restore sprites, sounds and text from
  `m_RegenerateInfo` / `m_LastActionInfo`.
- Native objects keep no state: their `serialize`/`deserialize` just return true. Instances whose payload is the
  "Unknown" marker are re-instantiated as plain instances.
- Natives that the reset callbacks read back (`get*Timer`, `get*Phase`) must return numbers; unimplemented ones
  return 0.0 (see `native_stub`).

## OMWS v2 and migration

A snapshot starts with the four bytes `OMWS` and a little-endian uint32 version.
The engine reads and writes version 2 only. Version 1 already stored 32-bit Squirrel
function prototypes, but used signed 64-bit fields for tagged integers, native
parameter checks and type masks, instruction offsets, suspension state, stack
positions and exception traps. Version 2 stores those fields as signed 32-bit
integers. Object IDs, lengths, frame metadata, double-encoded float values and
length-prefixed script callback data retain their original encodings.

Back up the save directory first. Extract ZIP exports and run the following from
the repository root for each plain file containing a v1 snapshot. Use Python 3.9+
and keep `scripts/nutdec.py` alongside the converter.

```sh
python3 scripts/convert_save.py old.dat new.dat
```

The filenames are examples. The converter expects exactly one v1 snapshot per
input file. It copies bytes before and after that snapshot unchanged and refuses
to overwrite an existing destination. It stops on truncated fields or values
outside the signed 32-bit range. Keep files without snapshots, including
thumbnails, unchanged. Test the converted file under the original filename
in a copy of the save directory and verify that the game resumes correctly.
