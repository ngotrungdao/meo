# Phase 10.1 source inventory

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

Frozen at 940f92b, revision 45. [Boundary audit](phase-10-native-audit.md) covers metadata-only operations, callback contracts and test evidence. Links point to the original source lines, with [Unicode paths updated for revision 46](phase-10-unicode.md). Use the frozen tree when files move.

The first table for each package lists public declarations and accessible class members. Entries beginning with an underscore are private. Class fields and exception layouts are defined at the linked declaration. The final column includes package-local externs reached through helper calls, including release callbacks and conditional paths. It is a conservative union across overloads. Follow cross-package calls through the target table. Native entry tables give the exact private declarations and provider headers.

Unless marked as a wait, calls are synchronous and can still block. A mutable NativeBuffer is borrowed for writing and a const one for reading. Native C input views expire at the end of the call. A c_out sink returns a tracked managed string, c_inout updates scoped storage and c_owned acquires a single owner. Release callbacks accompany acquisition. All paths retain V1 allocation and cleanup rules.

## console

ConsoleError, optional EOF and confirmed write counts. Async jobs retain private staging until acknowledgement. Print uses template formatting. UTF-8 conversion goes through [text](#text).

[Manifest and native selection](../../../stdlib/console/meo.toml)

| Source | Declaration | Effect | Local C targets |
| --- | --- | --- | --- |
| [api.meo:5](../../../stdlib/console/src/console/api.meo#L5) | `public exception ConsoleError` | type | see layout |
| [api.meo:25](../../../stdlib/console/src/console/api.meo#L25) | `public string? readLine()` | sync | meoConsoleBegin, meoConsoleEnd, meoConsoleRead |
| [api.meo:68](../../../stdlib/console/src/console/api.meo#L68) | `public string? readLineAsync()` | may suspend | meoConsoleArm, meoConsoleCommit, meoConsoleCreate, meoConsoleDrop, meoConsoleTake |
| [api.meo:102](../../../stdlib/console/src/console/api.meo#L102) | `public void write(string v_text)` | sync | meoConsoleWrite, meoConsoleWritten |
| [api.meo:106](../../../stdlib/console/src/console/api.meo#L106) | `public void writeError(string v_text)` | sync | meoConsoleWrite, meoConsoleWritten |
| [api.meo:110](../../../stdlib/console/src/console/api.meo#L110) | `public void print<T : value>(T? v_value)` | sync | meoConsoleWrite, meoConsoleWritten |
| [api.meo:125](../../../stdlib/console/src/console/api.meo#L125) | `public void writeAsync(string v_text)` | may suspend | meoConsoleArm, meoConsoleCreate, meoConsoleDrop, meoConsoleProgress, meoConsoleStage |
| [api.meo:129](../../../stdlib/console/src/console/api.meo#L129) | `public void writeErrorAsync(string v_text)` | may suspend | meoConsoleArm, meoConsoleCreate, meoConsoleDrop, meoConsoleProgress, meoConsoleStage |
| [api.meo:133](../../../stdlib/console/src/console/api.meo#L133) | `public void printAsync<T : value>(T? v_value)` | may suspend | meoConsoleArm, meoConsoleCreate, meoConsoleDrop, meoConsoleProgress, meoConsoleStage |

| Private declaration | C interface | Native provider |
| --- | --- | --- |
| [api.meo:11](../../../stdlib/console/src/console/api.meo#L11) | `extern "C" atomic_safe int64 meoConsoleRead(nativebuffer v_bytes, int64 v_start, int64 v_size, nativebuffer v_state);` | [console/console.h](../../../stdlib/console/native/console.h#L354) |
| [api.meo:12](../../../stdlib/console/src/console/api.meo#L12) | `extern "C" atomic_safe int64 meoConsoleWrite(nativebuffer v_bytes, int64 v_size, int64 v_capacity, int64 v_stream);` | [console/console.h](../../../stdlib/console/native/console.h#L195) |
| [api.meo:13](../../../stdlib/console/src/console/api.meo#L13) | `extern "C" atomic_safe int64 meoConsoleWritten(const nativebuffer v_bytes, int64 v_capacity);` | [console/console.h](../../../stdlib/console/native/console.h#L202) |
| [api.meo:15](../../../stdlib/console/src/console/api.meo#L15) | `extern "C" atomic_safe int64 meoConsoleBegin(nativebuffer v_state);` | [console/console.h](../../../stdlib/console/native/console.h#L220) |
| [api.meo:16](../../../stdlib/console/src/console/api.meo#L16) | `extern "C" atomic_safe void meoConsoleEnd(nativebuffer v_state);` | [console/console.h](../../../stdlib/console/native/console.h#L231) |
| [api.meo:17](../../../stdlib/console/src/console/api.meo#L17) | `extern "C" atomic_safe c_owned uint8 meoConsoleCreate();` | [console/console.h](../../../stdlib/console/native/console.h#L528) |
| [api.meo:18](../../../stdlib/console/src/console/api.meo#L18) | `extern "C" atomic_safe void meoConsoleDrop(c_inout uint8 v_job);` | [console/console.h](../../../stdlib/console/native/console.h#L533) |
| [api.meo:19](../../../stdlib/console/src/console/api.meo#L19) | `extern "C" atomic_safe void meoConsoleStage(nativeresource v_job, const nativebuffer v_data, int64 v_size, int64 v_stream);` | [console/console.h](../../../stdlib/console/native/console.h#L541) |
| [api.meo:20](../../../stdlib/console/src/console/api.meo#L20) | `extern "C" int64 meoConsoleArm(c_inout uint8 v_job, uint64 v_id);` | [console/console.h](../../../stdlib/console/native/console.h#L555) |
| [api.meo:21](../../../stdlib/console/src/console/api.meo#L21) | `extern "C" atomic_safe int64 meoConsoleProgress(nativeresource v_job);` | [console/console.h](../../../stdlib/console/native/console.h#L598) |
| [api.meo:22](../../../stdlib/console/src/console/api.meo#L22) | `extern "C" atomic_safe int64 meoConsoleTake(nativeresource v_job, nativebuffer v_data, int64 v_size);` | [console/console.h](../../../stdlib/console/native/console.h#L601) |
| [api.meo:23](../../../stdlib/console/src/console/api.meo#L23) | `extern "C" atomic_safe void meoConsoleCommit(nativeresource v_job);` | [console/console.h](../../../stdlib/console/native/console.h#L610) |

## filesystem

FileError retains the primary and close errors. Reads and writes borrow buffers, listing appends to caller storage and text operations stage managed output. Async reads use a scoped worker. UTF-8 conversion goes through [text](#text).

[Manifest and native selection](../../../stdlib/filesystem/meo.toml)

| Source | Declaration | Effect | Local C targets |
| --- | --- | --- | --- |
| [api.meo:5](../../../stdlib/filesystem/src/filesystem/api.meo#L5) | `public exception FileError` | type | see layout |
| [api.meo:12](../../../stdlib/filesystem/src/filesystem/api.meo#L12) | `public enum PathKind` | type | see layout |
| [api.meo:14](../../../stdlib/filesystem/src/filesystem/api.meo#L14) | `public struct FileInfo` | type | see layout |
| [api.meo:79](../../../stdlib/filesystem/src/filesystem/api.meo#L79) | `public int64 readAt(string v_path, NativeBuffer s_buffer, int64 v_offset)` | sync | meoFsField, meoFsRead |
| [api.meo:89](../../../stdlib/filesystem/src/filesystem/api.meo#L89) | `public int64 writeAt(string v_path, const NativeBuffer s_buffer, int64 v_length, int64 v_offset)` | sync | meoFsField, meoFsWrite |
| [api.meo:99](../../../stdlib/filesystem/src/filesystem/api.meo#L99) | `public void createFile(string v_path)` | sync | meoFsCreate, meoFsField |
| [api.meo:107](../../../stdlib/filesystem/src/filesystem/api.meo#L107) | `public void truncateFile(string v_path, int64 v_length)` | sync | meoFsField, meoFsTruncate |
| [api.meo:115](../../../stdlib/filesystem/src/filesystem/api.meo#L115) | `public FileInfo info(string v_path)` | sync | meoFsField, meoFsInfo |
| [api.meo:138](../../../stdlib/filesystem/src/filesystem/api.meo#L138) | `public string readText(string v_path)` | sync | meoFsCloseText, meoFsEncodingCode, meoFsField, meoFsFill, meoFsOpenText |
| [api.meo:142](../../../stdlib/filesystem/src/filesystem/api.meo#L142) | `public string readText(string v_path, int64 v_maxBytes)` | sync | meoFsCloseText, meoFsEncodingCode, meoFsField, meoFsFill, meoFsOpenText |
| [api.meo:205](../../../stdlib/filesystem/src/filesystem/api.meo#L205) | `public void writeText(string v_path, string v_text)` | sync | meoFsField, meoFsSaveSpace, meoFsSaveText, meoFsWriteText |
| [api.meo:206](../../../stdlib/filesystem/src/filesystem/api.meo#L206) | `public void saveText(string v_path, string v_text)` | sync | meoFsField, meoFsSaveSpace, meoFsSaveText, meoFsWriteText |
| [api.meo:222](../../../stdlib/filesystem/src/filesystem/api.meo#L222) | `public void createDirectory(string v_path)` | sync | meoFsField, meoFsPath |
| [api.meo:223](../../../stdlib/filesystem/src/filesystem/api.meo#L223) | `public void removeFile(string v_path)` | sync | meoFsField, meoFsPath |
| [api.meo:224](../../../stdlib/filesystem/src/filesystem/api.meo#L224) | `public void removeDirectory(string v_path)` | sync | meoFsField, meoFsPath |
| [api.meo:226](../../../stdlib/filesystem/src/filesystem/api.meo#L226) | `public void rename(string v_source, string v_destination)` | sync | meoFsField, meoFsRename |
| [api.meo:236](../../../stdlib/filesystem/src/filesystem/api.meo#L236) | `public void listDirectory(string v_path, List<string> s_names, int64 v_maxEntries, int64 v_maxBytes)` | sync | meoFsDirClose, meoFsDirOpen, meoFsField, meoFsNext |
| [api.meo:300](../../../stdlib/filesystem/src/filesystem/api.meo#L300) | `public string readTextAsync(string v_path)` | may suspend | meoFsBusyCode, meoFsEncodingCode, meoFsField, meoFsSetLimit, meoFsWorker |
| [api.meo:304](../../../stdlib/filesystem/src/filesystem/api.meo#L304) | `public string readTextAsync(string v_path, int64 v_maxBytes)` | may suspend | meoFsBusyCode, meoFsEncodingCode, meoFsField, meoFsSetLimit, meoFsWorker |

| Private declaration | C interface | Native provider |
| --- | --- | --- |
| [api.meo:20](../../../stdlib/filesystem/src/filesystem/api.meo#L20) | `extern "C" atomic_safe int64 meoFsField(const nativebuffer v_state, int64 v_index);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L344) |
| [api.meo:21](../../../stdlib/filesystem/src/filesystem/api.meo#L21) | `extern "C" atomic_safe int64 meoFsRead(nativebuffer v_state, int64 v_n, nativebuffer v_out, int64 v_capacity, int64 v_offset);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L352) |
| [api.meo:22](../../../stdlib/filesystem/src/filesystem/api.meo#L22) | `extern "C" atomic_safe int64 meoFsWrite(nativebuffer v_state, int64 v_n, const nativebuffer v_in, int64 v_capacity, int64 v_length, int64 v_offset);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L358) |
| [api.meo:23](../../../stdlib/filesystem/src/filesystem/api.meo#L23) | `extern "C" atomic_safe int64 meoFsCreate(nativebuffer v_state, int64 v_n);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L365) |
| [api.meo:24](../../../stdlib/filesystem/src/filesystem/api.meo#L24) | `extern "C" atomic_safe int64 meoFsTruncate(nativebuffer v_state, int64 v_n, int64 v_length);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L371) |
| [api.meo:25](../../../stdlib/filesystem/src/filesystem/api.meo#L25) | `extern "C" atomic_safe int64 meoFsInfo(nativebuffer v_state, int64 v_n);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L377) |
| [api.meo:130](../../../stdlib/filesystem/src/filesystem/api.meo#L130) | `extern "C" atomic_safe NativePtr meoFsOpenText(nativebuffer v_state, int64 v_n, int64 v_limit);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L667) |
| [api.meo:131](../../../stdlib/filesystem/src/filesystem/api.meo#L131) | `extern "C" atomic_safe c_int meoFsCloseText(c_release_if_nonzero NativePtr v_file);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L671) |
| [api.meo:132](../../../stdlib/filesystem/src/filesystem/api.meo#L132) | `extern "C" atomic_safe int64 meoFsFill(nativeresource v_file, nativebuffer v_state, nativebuffer v_out, int64 v_start, int64 v_end, int64 v_limit);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L717) |
| [api.meo:133](../../../stdlib/filesystem/src/filesystem/api.meo#L133) | `extern "C" atomic_safe int64 meoFsEncodingCode();` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L683) |
| [api.meo:134](../../../stdlib/filesystem/src/filesystem/api.meo#L134) | `extern "C" atomic_safe int64 meoFsWriteText(nativebuffer v_state, int64 v_n, const nativebuffer v_data, int64 v_size);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L749) |
| [api.meo:135](../../../stdlib/filesystem/src/filesystem/api.meo#L135) | `extern "C" atomic_safe int64 meoFsSaveSpace(nativebuffer v_state, int64 v_n);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L831) |
| [api.meo:136](../../../stdlib/filesystem/src/filesystem/api.meo#L136) | `extern "C" atomic_safe int64 meoFsSaveText(nativebuffer v_state, int64 v_n, const nativebuffer v_data, int64 v_size, nativebuffer v_work, int64 v_space);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L851) |
| [api.meo:208](../../../stdlib/filesystem/src/filesystem/api.meo#L208) | `extern "C" atomic_safe int64 meoFsPath(nativebuffer v_state, int64 v_n, int64 v_action);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L963) |
| [api.meo:209](../../../stdlib/filesystem/src/filesystem/api.meo#L209) | `extern "C" atomic_safe int64 meoFsRename(nativebuffer v_state, int64 v_n, nativebuffer v_target, int64 v_m);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L984) |
| [api.meo:210](../../../stdlib/filesystem/src/filesystem/api.meo#L210) | `extern "C" atomic_safe NativePtr meoFsDirOpen(nativebuffer v_state, int64 v_n, nativebuffer v_entry, int64 v_count, int64 v_bytes);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L1024) |
| [api.meo:211](../../../stdlib/filesystem/src/filesystem/api.meo#L211) | `extern "C" atomic_safe c_int meoFsDirClose(c_release_if_nonzero NativePtr v_search);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L1063) |
| [api.meo:212](../../../stdlib/filesystem/src/filesystem/api.meo#L212) | `extern "C" atomic_safe int64 meoFsNext(nativeresource v_search, nativebuffer v_state, nativebuffer v_entry, int64 v_first, int64 v_count, int64 v_bytes);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L1071) |
| [api.meo:270](../../../stdlib/filesystem/src/filesystem/api.meo#L270) | `extern "C" int64 meoFsWorker(c_inout uint8 v_state, int64 v_size, NativePtr v_sink);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L1135) |
| [api.meo:271](../../../stdlib/filesystem/src/filesystem/api.meo#L271) | `extern "C" atomic_safe int64 meoFsBusyCode();` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L1128) |
| [api.meo:272](../../../stdlib/filesystem/src/filesystem/api.meo#L272) | `extern "C" atomic_safe int64 meoFsSetLimit(nativebuffer v_state, int64 v_size, int64 v_limit);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L1129) |

## process

ProcessError maps startup, argument, child and wait failures. ChildProcess owns one native child. waitAsync retains a watch through disarm. Argument encoding and decoding use [text](#text).

[Manifest and native selection](../../../stdlib/process/meo.toml)

| Source | Declaration | Effect | Local C targets |
| --- | --- | --- | --- |
| [api.meo:5](../../../stdlib/process/src/process/api.meo#L5) | `public flags StreamReady` | type | see layout |
| [api.meo:7](../../../stdlib/process/src/process/api.meo#L7) | `public exception ProcessError` | type | see layout |
| [api.meo:55](../../../stdlib/process/src/process/api.meo#L55) | `public int64 argumentCount()` | sync | meoProcessCount, meoProcessEncodingError |
| [api.meo:59](../../../stdlib/process/src/process/api.meo#L59) | `public string? argumentAt(int64 v_index)` | sync | meoProcessArgument, meoProcessEncodingError |
| [api.meo:63](../../../stdlib/process/src/process/api.meo#L63) | `public void setExitCode(int64 v_code)` | sync | meoProcessExit |
| [api.meo:107](../../../stdlib/process/src/process/api.meo#L107) | `public class ChildProcess` | type | see layout |
| [api.meo:110](../../../stdlib/process/src/process/api.meo#L110) | `ChildProcess / constructor(string v_executable, List<string> w_arguments)` | sync | meoChildCreate, meoChildDrop, meoChildStart |
| [api.meo:140](../../../stdlib/process/src/process/api.meo#L140) | `ChildProcess / bool closeStdin()` | sync | meoChildCloseInput |
| [api.meo:144](../../../stdlib/process/src/process/api.meo#L144) | `ChildProcess / int64? exitCode()` | sync | meoChildExit |
| [api.meo:151](../../../stdlib/process/src/process/api.meo#L151) | `ChildProcess / int64 readStdout(NativeBuffer s_data, int64 v_offset, int64 v_length)` | sync | meoChildRead |
| [api.meo:155](../../../stdlib/process/src/process/api.meo#L155) | `ChildProcess / int64 readStderr(NativeBuffer s_data, int64 v_offset, int64 v_length)` | sync | meoChildRead |
| [api.meo:159](../../../stdlib/process/src/process/api.meo#L159) | `ChildProcess / int64 writeStdin(const NativeBuffer s_data, int64 v_offset, int64 v_length)` | sync | meoChildWrite |
| [api.meo:164](../../../stdlib/process/src/process/api.meo#L164) | `ChildProcess / StreamReady waitAsync(StreamReady v_interests, int64 v_timeout)` | may suspend | meoChildClock, meoChildWait, meoWatchArm, meoWatchCreate, meoWatchDrop, meoWatchPrepare |
| [api.meo:192](../../../stdlib/process/src/process/api.meo#L192) | `ChildProcess / StreamReady wait(StreamReady v_interests, int64 v_timeout)` | sync | meoChildWait |

| Private declaration | C interface | Native provider |
| --- | --- | --- |
| [api.meo:12](../../../stdlib/process/src/process/api.meo#L12) | `extern "C" atomic_safe int64 meoProcessArgument(int64 v_index, nativebuffer v_bytes, int64 v_capacity);` | [process/process.h](../../../stdlib/process/native/process.h#L49) |
| [api.meo:13](../../../stdlib/process/src/process/api.meo#L13) | `extern "C" atomic_safe int64 meoProcessCount();` | [process/process.h](../../../stdlib/process/native/process.h#L79) |
| [api.meo:14](../../../stdlib/process/src/process/api.meo#L14) | `extern "C" atomic_safe int64 meoProcessEncodingError();` | [process/process.h](../../../stdlib/process/native/process.h#L84) |
| [api.meo:15](../../../stdlib/process/src/process/api.meo#L15) | `extern "C" atomic_safe void meoProcessExit(uint32 v_code);` | [process/process.h](../../../stdlib/process/native/process.h#L9) |
| [api.meo:68](../../../stdlib/process/src/process/api.meo#L68) | `extern "C" atomic_safe c_owned uint8 meoChildCreate();` | [process/process.h](../../../stdlib/process/native/process.h#L1463) |
| [api.meo:69](../../../stdlib/process/src/process/api.meo#L69) | `extern "C" atomic_safe void meoChildDrop(c_inout uint8 v_handle);` | [process/process.h](../../../stdlib/process/native/process.h#L1472) |
| [api.meo:70](../../../stdlib/process/src/process/api.meo#L70) | `extern "C" atomic_safe int64 meoChildStart(nativeresource v_child, const nativebuffer v_data, int64 v_size, int64 v_count);` | [process/process.h](../../../stdlib/process/native/process.h#L1482) |
| [api.meo:71](../../../stdlib/process/src/process/api.meo#L71) | `extern "C" atomic_safe int64 meoChildRead(nativeresource v_child, int64 v_stream, nativebuffer v_data, int64 v_size, int64 v_offset, int64 v_length);` | [process/process.h](../../../stdlib/process/native/process.h#L1513) |
| [api.meo:72](../../../stdlib/process/src/process/api.meo#L72) | `extern "C" atomic_safe int64 meoChildWrite(nativeresource v_child, const nativebuffer v_data, int64 v_size, int64 v_offset, int64 v_length);` | [process/process.h](../../../stdlib/process/native/process.h#L1518) |
| [api.meo:73](../../../stdlib/process/src/process/api.meo#L73) | `extern "C" atomic_safe int64 meoChildCloseInput(nativeresource v_child);` | [process/process.h](../../../stdlib/process/native/process.h#L1522) |
| [api.meo:74](../../../stdlib/process/src/process/api.meo#L74) | `extern "C" atomic_safe int64 meoChildExit(nativeresource v_child);` | [process/process.h](../../../stdlib/process/native/process.h#L1526) |
| [api.meo:75](../../../stdlib/process/src/process/api.meo#L75) | `extern "C" atomic_safe int64 meoChildClock();` | [process/process.h](../../../stdlib/process/native/process.h#L1353) |
| [api.meo:76](../../../stdlib/process/src/process/api.meo#L76) | `extern "C" atomic_safe c_owned uint8 meoWatchCreate();` | [process/process.h](../../../stdlib/process/native/process.h#L1405) |
| [api.meo:77](../../../stdlib/process/src/process/api.meo#L77) | `extern "C" atomic_safe void meoWatchDrop(c_inout uint8 v_watch);` | [process/process.h](../../../stdlib/process/native/process.h#L1410) |
| [api.meo:78](../../../stdlib/process/src/process/api.meo#L78) | `extern "C" atomic_safe int64 meoWatchPrepare(nativeresource v_watch, nativeresource v_child, int64 v_mask);` | [process/process.h](../../../stdlib/process/native/process.h#L1416) |
| [api.meo:79](../../../stdlib/process/src/process/api.meo#L79) | `extern "C" int64 meoWatchArm(c_inout uint8 v_watch, uint64 v_id);` | [process/process.h](../../../stdlib/process/native/process.h#L1436) |
| [api.meo:80](../../../stdlib/process/src/process/api.meo#L80) | `extern "C" int64 meoChildWait(nativeresource v_child, int64 v_mask, int64 v_timeout);` | [process/process.h](../../../stdlib/process/native/process.h#L1530) |

## native

NativeStringError carries a reason and offset. Utf8Decoder owns its pending tail. Decoded strings are independent. Bounded conversions are described in the audit.

[Manifest and native selection](../../../stdlib/native/meo.toml)

| Source | Declaration | Effect | Local C targets |
| --- | --- | --- | --- |
| [api.meo:3](../../../stdlib/native/src/native/api.meo#L3) | `public exception NativeStringError` | type | see layout |
| [native.meo:13](../../../stdlib/native/src/native/native.meo#L13) | `public class Utf8Decoder` | type | see layout |
| [native.meo:35](../../../stdlib/native/src/native/native.meo#L35) | `Utf8Decoder / string decode(const NativeBuffer s_data, int64 v_offset, int64 v_length)` | sync | meoStreamAppend, meoStreamPrefix |
| [native.meo:68](../../../stdlib/native/src/native/native.meo#L68) | `Utf8Decoder / void finish()` | sync | Meo or storage API |

| Private declaration | C interface | Native provider |
| --- | --- | --- |
| [native.meo:3](../../../stdlib/native/src/native/native.meo#L3) | `extern "C" atomic_safe int64 meoStreamPrefix(const nativebuffer v_data, int64 v_size, int64 v_start, int64 v_length);` | [native/stream.h](../../../stdlib/native/native/stream.h#L10) |
| [native.meo:4](../../../stdlib/native/src/native/native.meo#L4) | `extern "C" atomic_safe void meoStreamAppend(nativebuffer v_out, int64 v_size, const nativebuffer v_in, int64 v_start, int64 v_length);` | [native/stream.h](../../../stdlib/native/native/stream.h#L38) |

## net

NetworkError is constructed by the private raiseRuntimeError adapter. The two owners and eight operations are manifest declarations detailed in the audit.

[Manifest and native selection](../../../stdlib/net/meo.toml). For the two owners and eight operations added to source after this inventory, see [revision 47](phase-10-tcp-source.md).

| Source | Declaration | Effect | Local C targets |
| --- | --- | --- | --- |
| [api.meo:3](../../../stdlib/net/src/net/api.meo#L3) | `public exception NetworkError` | type | see layout |

## text

String results are managed. Scalar queries return values. Failed tryParse calls return null and strict parsing throws ConversionError. UTF-8 access uses NativeStringError. V1 range and invalid argument rules still apply. Private formatter, template and join roles are selected through default-bindings.toml.

[Manifest and native selection](../../../stdlib/text/meo.toml)

| Source | Declaration | Effect | Local C targets |
| --- | --- | --- | --- |
| [api.meo:5](../../../stdlib/text/src/text/api.meo#L5) | `public string decodeUtf8(const NativeBuffer s_bytes, int64 v_offset, int64 v_length)` | sync | Meo or storage API |
| [api.meo:9](../../../stdlib/text/src/text/api.meo#L9) | `public int64 encodeUtf8(string v_text, NativeBuffer s_bytes, int64 v_offset)` | sync | Meo or storage API |
| [case.meo:5](../../../stdlib/text/src/text/case.meo#L5) | `public string toLower(string v_receiver)` | sync | meo_text_to_lower |
| [case.meo:11](../../../stdlib/text/src/text/case.meo#L11) | `public string toUpper(string v_receiver)` | sync | meo_text_to_upper |
| [case.meo:17](../../../stdlib/text/src/text/case.meo#L17) | `public string toTitle(string v_receiver)` | sync | meo_text_to_title |
| [case.meo:23](../../../stdlib/text/src/text/case.meo#L23) | `public string toLowerLocale(string v_receiver, string v_locale)` | sync | meo_text_lower_locale |
| [case.meo:29](../../../stdlib/text/src/text/case.meo#L29) | `public string toUpperLocale(string v_receiver, string v_locale)` | sync | meo_text_upper_locale |
| [case.meo:35](../../../stdlib/text/src/text/case.meo#L35) | `public string toTitleWords(string v_receiver)` | sync | meo_text_title_words |
| [case.meo:41](../../../stdlib/text/src/text/case.meo#L41) | `public string toTitleWordsLocale(string v_receiver, string v_locale)` | sync | meo_text_title_words_locale |
| [case.meo:47](../../../stdlib/text/src/text/case.meo#L47) | `public bool equalFold(string v_receiver, string v_other)` | sync | meo_text_equal_fold |
| [normalization.meo:5](../../../stdlib/text/src/text/normalization.meo#L5) | `public string normalizeNFC(string v_receiver)` | sync | meo_text_nfc |
| [normalization.meo:11](../../../stdlib/text/src/text/normalization.meo#L11) | `public string normalizeNFD(string v_receiver)` | sync | meo_text_nfd |
| [normalization.meo:17](../../../stdlib/text/src/text/normalization.meo#L17) | `public string normalizeNFKC(string v_receiver)` | sync | meo_text_nfkc |
| [normalization.meo:23](../../../stdlib/text/src/text/normalization.meo#L23) | `public string normalizeNFKD(string v_receiver)` | sync | meo_text_nfkd |
| [parse_float.meo:5](../../../stdlib/text/src/text/parse_float.meo#L5) | `public float32 parseFloat32(string v_receiver)` | sync | meo_text_try_parse_float32 |
| [parse_float.meo:9](../../../stdlib/text/src/text/parse_float.meo#L9) | `public float32? tryParseFloat32(string v_receiver)` | sync | meo_text_try_parse_float32 |
| [parse_float.meo:20](../../../stdlib/text/src/text/parse_float.meo#L20) | `public float64 parseFloat64(string v_receiver)` | sync | meo_text_try_parse_float64 |
| [parse_float.meo:24](../../../stdlib/text/src/text/parse_float.meo#L24) | `public float64? tryParseFloat64(string v_receiver)` | sync | meo_text_try_parse_float64 |
| [parse_integer.meo:5](../../../stdlib/text/src/text/parse_integer.meo#L5) | `public int8 parseInt8(string v_receiver)` | sync | meo_text_try_parse_int64 |
| [parse_integer.meo:9](../../../stdlib/text/src/text/parse_integer.meo#L9) | `public int8? tryParseInt8(string v_receiver)` | sync | meo_text_try_parse_int64 |
| [parse_integer.meo:18](../../../stdlib/text/src/text/parse_integer.meo#L18) | `public int16 parseInt16(string v_receiver)` | sync | meo_text_try_parse_int64 |
| [parse_integer.meo:22](../../../stdlib/text/src/text/parse_integer.meo#L22) | `public int16? tryParseInt16(string v_receiver)` | sync | meo_text_try_parse_int64 |
| [parse_integer.meo:31](../../../stdlib/text/src/text/parse_integer.meo#L31) | `public int32 parseInt32(string v_receiver)` | sync | meo_text_try_parse_int64 |
| [parse_integer.meo:35](../../../stdlib/text/src/text/parse_integer.meo#L35) | `public int32? tryParseInt32(string v_receiver)` | sync | meo_text_try_parse_int64 |
| [parse_integer.meo:44](../../../stdlib/text/src/text/parse_integer.meo#L44) | `public int64 parseInt64(string v_receiver)` | sync | meo_text_try_parse_int64 |
| [parse_integer.meo:48](../../../stdlib/text/src/text/parse_integer.meo#L48) | `public int64? tryParseInt64(string v_receiver)` | sync | meo_text_try_parse_int64 |
| [parse_integer.meo:57](../../../stdlib/text/src/text/parse_integer.meo#L57) | `public uint8 parseUInt8(string v_receiver)` | sync | meo_text_try_parse_int64 |
| [parse_integer.meo:61](../../../stdlib/text/src/text/parse_integer.meo#L61) | `public uint8? tryParseUInt8(string v_receiver)` | sync | meo_text_try_parse_int64 |
| [parse_integer.meo:70](../../../stdlib/text/src/text/parse_integer.meo#L70) | `public uint16 parseUInt16(string v_receiver)` | sync | meo_text_try_parse_int64 |
| [parse_integer.meo:74](../../../stdlib/text/src/text/parse_integer.meo#L74) | `public uint16? tryParseUInt16(string v_receiver)` | sync | meo_text_try_parse_int64 |
| [parse_integer.meo:83](../../../stdlib/text/src/text/parse_integer.meo#L83) | `public uint32 parseUInt32(string v_receiver)` | sync | meo_text_try_parse_int64 |
| [parse_integer.meo:87](../../../stdlib/text/src/text/parse_integer.meo#L87) | `public uint32? tryParseUInt32(string v_receiver)` | sync | meo_text_try_parse_int64 |
| [parse_integer.meo:98](../../../stdlib/text/src/text/parse_integer.meo#L98) | `public uint64 parseUInt64(string v_receiver)` | sync | meo_text_try_parse_uint64 |
| [parse_integer.meo:102](../../../stdlib/text/src/text/parse_integer.meo#L102) | `public uint64? tryParseUInt64(string v_receiver)` | sync | meo_text_try_parse_uint64 |
| [parse_scalar.meo:5](../../../stdlib/text/src/text/parse_scalar.meo#L5) | `public bool parseBool(string v_receiver)` | sync | meo_text_try_parse_bool |
| [parse_scalar.meo:9](../../../stdlib/text/src/text/parse_scalar.meo#L9) | `public bool? tryParseBool(string v_receiver)` | sync | meo_text_try_parse_bool |
| [parse_scalar.meo:20](../../../stdlib/text/src/text/parse_scalar.meo#L20) | `public char4 parseChar4(string v_receiver)` | sync | meo_text_try_parse_char4 |
| [parse_scalar.meo:24](../../../stdlib/text/src/text/parse_scalar.meo#L24) | `public char4? tryParseChar4(string v_receiver)` | sync | meo_text_try_parse_char4 |
| [search.meo:5](../../../stdlib/text/src/text/search.meo#L5) | `public bool contains(string v_receiver, string v_pattern)` | sync | meo_text_contains |
| [search.meo:11](../../../stdlib/text/src/text/search.meo#L11) | `public bool containsAny(string v_receiver, string v_chars)` | sync | meo_text_contains_any |
| [search.meo:17](../../../stdlib/text/src/text/search.meo#L17) | `public bool containsRune(string v_receiver, int64 v_rune)` | sync | meo_text_contains_rune |
| [search.meo:23](../../../stdlib/text/src/text/search.meo#L23) | `public int64 count(string v_receiver, string v_part)` | sync | meo_text_count |
| [search.meo:29](../../../stdlib/text/src/text/search.meo#L29) | `public int64 codePointCount(string v_receiver)` | sync | meo_text_code_point_count |
| [search.meo:35](../../../stdlib/text/src/text/search.meo#L35) | `public int64 indexOf(string v_receiver, string v_part)` | sync | meo_text_index_of |
| [search.meo:41](../../../stdlib/text/src/text/search.meo#L41) | `public int64 lastIndexOf(string v_receiver, string v_part)` | sync | meo_text_last_index_of |
| [search.meo:47](../../../stdlib/text/src/text/search.meo#L47) | `public bool startsWith(string v_receiver, string v_prefix)` | sync | meo_text_starts_with |
| [search.meo:53](../../../stdlib/text/src/text/search.meo#L53) | `public bool endsWith(string v_receiver, string v_suffix)` | sync | meo_text_ends_with |
| [search.meo:59](../../../stdlib/text/src/text/search.meo#L59) | `public int64 compare(string v_receiver, string v_other)` | sync | meo_text_compare |
| [transform.meo:5](../../../stdlib/text/src/text/transform.meo#L5) | `public string repeat(string v_receiver, int64 v_count)` | sync | meo_text_repeat |
| [transform.meo:11](../../../stdlib/text/src/text/transform.meo#L11) | `public string replace(string v_receiver, string v_pattern, string v_replacement, int64 v_limit)` | sync | meo_text_replace_matches |
| [transform.meo:17](../../../stdlib/text/src/text/transform.meo#L17) | `public string replaceAll(string v_receiver, string v_pattern, string v_replacement)` | sync | meo_text_replace_all |
| [transform.meo:23](../../../stdlib/text/src/text/transform.meo#L23) | `public string slice(string v_receiver, int64 v_start, int64 v_end)` | sync | meo_text_slice |
| [trim.meo:5](../../../stdlib/text/src/text/trim.meo#L5) | `public string trim(string v_receiver)` | sync | meo_text_trim_into |
| [trim.meo:11](../../../stdlib/text/src/text/trim.meo#L11) | `public string trimSpace(string v_receiver)` | sync | meo_text_trim_space |
| [trim.meo:17](../../../stdlib/text/src/text/trim.meo#L17) | `public string trimChars(string v_receiver, string v_chars)` | sync | meo_text_trim_chars |
| [trim.meo:23](../../../stdlib/text/src/text/trim.meo#L23) | `public string trimLeft(string v_receiver, string v_chars)` | sync | meo_text_trim_left |
| [trim.meo:29](../../../stdlib/text/src/text/trim.meo#L29) | `public string trimRight(string v_receiver, string v_chars)` | sync | meo_text_trim_right |
| [trim.meo:35](../../../stdlib/text/src/text/trim.meo#L35) | `public string trimPrefix(string v_receiver, string v_prefix)` | sync | meo_text_trim_prefix |
| [trim.meo:41](../../../stdlib/text/src/text/trim.meo#L41) | `public string trimSuffix(string v_receiver, string v_suffix)` | sync | meo_text_trim_suffix |

| Private declaration | C interface | Native provider |
| --- | --- | --- |
| [case.meo:3](../../../stdlib/text/src/text/case.meo#L3) | `extern "C" atomic_safe c_out string meo_text_to_lower(c_in string v_receiver);` | [textcase/unicode_case.h](../../../stdlib/text/native/unicode/unicode_case.h#L82) |
| [case.meo:9](../../../stdlib/text/src/text/case.meo#L9) | `extern "C" atomic_safe c_out string meo_text_to_upper(c_in string v_receiver);` | [textcase/unicode_case.h](../../../stdlib/text/native/unicode/unicode_case.h#L86) |
| [case.meo:15](../../../stdlib/text/src/text/case.meo#L15) | `extern "C" atomic_safe c_out string meo_text_to_title(c_in string v_receiver);` | [textcase/unicode_case.h](../../../stdlib/text/native/unicode/unicode_case.h#L90) |
| [case.meo:21](../../../stdlib/text/src/text/case.meo#L21) | `extern "C" atomic_safe c_out string meo_text_lower_locale(c_in string v_receiver, c_in string v_locale);` | [textcase/locale.h](../../../stdlib/text/native/unicode/locale.h#L68) |
| [case.meo:27](../../../stdlib/text/src/text/case.meo#L27) | `extern "C" atomic_safe c_out string meo_text_upper_locale(c_in string v_receiver, c_in string v_locale);` | [textcase/locale.h](../../../stdlib/text/native/unicode/locale.h#L71) |
| [case.meo:33](../../../stdlib/text/src/text/case.meo#L33) | `extern "C" atomic_safe c_out string meo_text_title_words(c_in string v_receiver);` | [textcase/words.h](../../../stdlib/text/native/unicode/words.h#L71) |
| [case.meo:39](../../../stdlib/text/src/text/case.meo#L39) | `extern "C" atomic_safe c_out string meo_text_title_words_locale(c_in string v_receiver, c_in string v_locale);` | [textcase/words.h](../../../stdlib/text/native/unicode/words.h#L54) |
| [case.meo:45](../../../stdlib/text/src/text/case.meo#L45) | `extern "C" atomic_safe bool meo_text_equal_fold(c_in string v_receiver, c_in string v_other);` | [textcase/unicode_case.h](../../../stdlib/text/native/unicode/unicode_case.h#L113) |
| [format_float.meo:4](../../../stdlib/text/src/text/format_float.meo#L4) | `extern "C" atomic_safe c_out string meo_text_append_float32(float32 v_value);` | [text/floating.h](../../../stdlib/text/native/floating.h#L280) |
| [format_float.meo:7](../../../stdlib/text/src/text/format_float.meo#L7) | `extern "C" atomic_safe c_out string meo_text_append_float64(float64 v_value);` | [text/floating.h](../../../stdlib/text/native/floating.h#L287) |
| [format_integer.meo:4](../../../stdlib/text/src/text/format_integer.meo#L4) | `extern "C" atomic_safe c_out string meo_text_append_int8(int8 v_value);` | [text/integer.h](../../../stdlib/text/native/integer.h#L70) |
| [format_integer.meo:7](../../../stdlib/text/src/text/format_integer.meo#L7) | `extern "C" atomic_safe c_out string meo_text_append_int16(int16 v_value);` | [text/integer.h](../../../stdlib/text/native/integer.h#L77) |
| [format_integer.meo:10](../../../stdlib/text/src/text/format_integer.meo#L10) | `extern "C" atomic_safe c_out string meo_text_append_int32(int32 v_value);` | [text/integer.h](../../../stdlib/text/native/integer.h#L84) |
| [format_integer.meo:13](../../../stdlib/text/src/text/format_integer.meo#L13) | `extern "C" atomic_safe c_out string meo_text_append_int(int64 v_value);` | [text/integer.h](../../../stdlib/text/native/integer.h#L61) |
| [format_integer.meo:16](../../../stdlib/text/src/text/format_integer.meo#L16) | `extern "C" atomic_safe c_out string meo_text_append_uint8(uint8 v_value);` | [text/integer.h](../../../stdlib/text/native/integer.h#L91) |
| [format_integer.meo:19](../../../stdlib/text/src/text/format_integer.meo#L19) | `extern "C" atomic_safe c_out string meo_text_append_uint16(uint16 v_value);` | [text/integer.h](../../../stdlib/text/native/integer.h#L98) |
| [format_integer.meo:22](../../../stdlib/text/src/text/format_integer.meo#L22) | `extern "C" atomic_safe c_out string meo_text_append_uint32(uint32 v_value);` | [text/integer.h](../../../stdlib/text/native/integer.h#L105) |
| [format_integer.meo:25](../../../stdlib/text/src/text/format_integer.meo#L25) | `extern "C" atomic_safe c_out string meo_text_append_uint(uint64 v_value);` | [text/integer.h](../../../stdlib/text/native/integer.h#L54) |
| [format_scalar.meo:4](../../../stdlib/text/src/text/format_scalar.meo#L4) | `extern "C" atomic_safe c_out string meo_text_append_bool(bool v_value);` | [text/utilities.h](../../../stdlib/text/native/utilities.h#L4) |
| [format_scalar.meo:7](../../../stdlib/text/src/text/format_scalar.meo#L7) | `extern "C" atomic_safe c_out string meo_text_append_char4(char4 v_value);` | [text/utilities.h](../../../stdlib/text/native/utilities.h#L11) |
| [join.meo:4](../../../stdlib/text/src/text/join.meo#L4) | `extern "C" atomic_safe c_out string meo_text_join(uint64 v_view, c_in string v_separator);` | [text/join.h](../../../stdlib/text/native/join.h#L5) |
| [normalization.meo:3](../../../stdlib/text/src/text/normalization.meo#L3) | `extern "C" atomic_safe c_out string meo_text_nfc(c_in string v_receiver);` | [textcase/normalization.h](../../../stdlib/text/native/unicode/normalization.h#L103) |
| [normalization.meo:9](../../../stdlib/text/src/text/normalization.meo#L9) | `extern "C" atomic_safe c_out string meo_text_nfd(c_in string v_receiver);` | [textcase/normalization.h](../../../stdlib/text/native/unicode/normalization.h#L104) |
| [normalization.meo:15](../../../stdlib/text/src/text/normalization.meo#L15) | `extern "C" atomic_safe c_out string meo_text_nfkc(c_in string v_receiver);` | [textcase/normalization.h](../../../stdlib/text/native/unicode/normalization.h#L105) |
| [normalization.meo:21](../../../stdlib/text/src/text/normalization.meo#L21) | `extern "C" atomic_safe c_out string meo_text_nfkd(c_in string v_receiver);` | [textcase/normalization.h](../../../stdlib/text/native/unicode/normalization.h#L106) |
| [parse_float.meo:3](../../../stdlib/text/src/text/parse_float.meo#L3) | `extern "C" atomic_safe float32 meo_text_try_parse_float32(c_in string v_receiver, c_inout uint8 v_present);` | [text/floating.h](../../../stdlib/text/native/floating.h#L152) |
| [parse_float.meo:18](../../../stdlib/text/src/text/parse_float.meo#L18) | `extern "C" atomic_safe float64 meo_text_try_parse_float64(c_in string v_receiver, c_inout uint8 v_present);` | [text/floating.h](../../../stdlib/text/native/floating.h#L158) |
| [parse_integer.meo:3](../../../stdlib/text/src/text/parse_integer.meo#L3) | `extern "C" atomic_safe int64 meo_text_try_parse_int64(c_in string v_receiver, c_inout uint8 v_present);` | [text/integer.h](../../../stdlib/text/native/integer.h#L30) |
| [parse_integer.meo:96](../../../stdlib/text/src/text/parse_integer.meo#L96) | `extern "C" atomic_safe uint64 meo_text_try_parse_uint64(c_in string v_receiver, c_inout uint8 v_present);` | [text/integer.h](../../../stdlib/text/native/integer.h#L25) |
| [parse_scalar.meo:3](../../../stdlib/text/src/text/parse_scalar.meo#L3) | `extern "C" atomic_safe uint8 meo_text_try_parse_bool(c_in string v_receiver, c_inout uint8 v_present);` | [text/utilities.h](../../../stdlib/text/native/utilities.h#L20) |
| [parse_scalar.meo:18](../../../stdlib/text/src/text/parse_scalar.meo#L18) | `extern "C" atomic_safe char4 meo_text_try_parse_char4(c_in string v_receiver, c_inout uint8 v_present);` | [text/utilities.h](../../../stdlib/text/native/utilities.h#L28) |
| [search.meo:3](../../../stdlib/text/src/text/search.meo#L3) | `extern "C" atomic_safe bool meo_text_contains(c_in string v_receiver, c_in string v_pattern);` | [text/operations.h](../../../stdlib/text/native/operations.h#L20) |
| [search.meo:9](../../../stdlib/text/src/text/search.meo#L9) | `extern "C" atomic_safe bool meo_text_contains_any(c_in string v_receiver, c_in string v_chars);` | [text/operations.h](../../../stdlib/text/native/operations.h#L78) |
| [search.meo:15](../../../stdlib/text/src/text/search.meo#L15) | `extern "C" atomic_safe bool meo_text_contains_rune(c_in string v_receiver, int64 v_rune);` | [text/operations.h](../../../stdlib/text/native/operations.h#L64) |
| [search.meo:21](../../../stdlib/text/src/text/search.meo#L21) | `extern "C" atomic_safe int64 meo_text_count(c_in string v_receiver, c_in string v_part);` | [text/operations.h](../../../stdlib/text/native/operations.h#L113) |
| [search.meo:27](../../../stdlib/text/src/text/search.meo#L27) | `extern "C" atomic_safe int64 meo_text_code_point_count(c_in string v_receiver);` | [text/operations.h](../../../stdlib/text/native/operations.h#L40) |
| [search.meo:33](../../../stdlib/text/src/text/search.meo#L33) | `extern "C" atomic_safe int64 meo_text_index_of(c_in string v_receiver, c_in string v_part);` | [text/operations.h](../../../stdlib/text/native/operations.h#L90) |
| [search.meo:39](../../../stdlib/text/src/text/search.meo#L39) | `extern "C" atomic_safe int64 meo_text_last_index_of(c_in string v_receiver, c_in string v_part);` | [text/operations.h](../../../stdlib/text/native/operations.h#L98) |
| [search.meo:45](../../../stdlib/text/src/text/search.meo#L45) | `extern "C" atomic_safe bool meo_text_starts_with(c_in string v_receiver, c_in string v_prefix);` | [text/operations.h](../../../stdlib/text/native/operations.h#L26) |
| [search.meo:51](../../../stdlib/text/src/text/search.meo#L51) | `extern "C" atomic_safe bool meo_text_ends_with(c_in string v_receiver, c_in string v_suffix);` | [text/operations.h](../../../stdlib/text/native/operations.h#L33) |
| [search.meo:57](../../../stdlib/text/src/text/search.meo#L57) | `extern "C" atomic_safe int64 meo_text_compare(c_in string v_receiver, c_in string v_other);` | [text/operations.h](../../../stdlib/text/native/operations.h#L135) |
| [template.meo:4](../../../stdlib/text/src/text/template.meo#L4) | `extern "C" atomic_safe c_out string meo_text_template_start();` | [text/template.h](../../../stdlib/text/native/template.h#L8) |
| [template.meo:7](../../../stdlib/text/src/text/template.meo#L7) | `extern "C" atomic_safe c_out string meo_text_template_literal(c_in string v_part);` | [text/template.h](../../../stdlib/text/native/template.h#L14) |
| [template.meo:10](../../../stdlib/text/src/text/template.meo#L10) | `extern "C" atomic_safe c_out string meo_text_template_text(c_in string v_part);` | [text/template.h](../../../stdlib/text/native/template.h#L20) |
| [template.meo:13](../../../stdlib/text/src/text/template.meo#L13) | `extern "C" atomic_safe c_out string meo_text_template_null();` | [text/template.h](../../../stdlib/text/native/template.h#L26) |
| [template.meo:16](../../../stdlib/text/src/text/template.meo#L16) | `extern "C" atomic_safe c_out string meo_text_template_finish();` | [text/template.h](../../../stdlib/text/native/template.h#L32) |
| [transform.meo:3](../../../stdlib/text/src/text/transform.meo#L3) | `extern "C" atomic_safe c_out string meo_text_repeat(c_in string v_receiver, int64 v_count);` | [text/operations.h](../../../stdlib/text/native/operations.h#L271) |
| [transform.meo:9](../../../stdlib/text/src/text/transform.meo#L9) | `extern "C" atomic_safe c_out string meo_text_replace_matches(c_in string v_receiver, c_in string v_pattern, c_in string v_replacement, int64 v_limit);` | [text/operations.h](../../../stdlib/text/native/operations.h#L238) |
| [transform.meo:15](../../../stdlib/text/src/text/transform.meo#L15) | `extern "C" atomic_safe c_out string meo_text_replace_all(c_in string v_receiver, c_in string v_pattern, c_in string v_replacement);` | [text/operations.h](../../../stdlib/text/native/operations.h#L265) |
| [transform.meo:21](../../../stdlib/text/src/text/transform.meo#L21) | `extern "C" atomic_safe c_out string meo_text_slice(c_in string v_receiver, int64 v_start, int64 v_end);` | [text/operations.h](../../../stdlib/text/native/operations.h#L163) |
| [trim.meo:3](../../../stdlib/text/src/text/trim.meo#L3) | `extern "C" atomic_safe c_out string meo_text_trim_into(c_in string v_receiver);` | [text/operations.h](../../../stdlib/text/native/operations.h#L208) |
| [trim.meo:9](../../../stdlib/text/src/text/trim.meo#L9) | `extern "C" atomic_safe c_out string meo_text_trim_space(c_in string v_receiver);` | [text/operations.h](../../../stdlib/text/native/operations.h#L214) |
| [trim.meo:15](../../../stdlib/text/src/text/trim.meo#L15) | `extern "C" atomic_safe c_out string meo_text_trim_chars(c_in string v_receiver, c_in string v_chars);` | [text/operations.h](../../../stdlib/text/native/operations.h#L220) |
| [trim.meo:21](../../../stdlib/text/src/text/trim.meo#L21) | `extern "C" atomic_safe c_out string meo_text_trim_left(c_in string v_receiver, c_in string v_chars);` | [text/operations.h](../../../stdlib/text/native/operations.h#L226) |
| [trim.meo:27](../../../stdlib/text/src/text/trim.meo#L27) | `extern "C" atomic_safe c_out string meo_text_trim_right(c_in string v_receiver, c_in string v_chars);` | [text/operations.h](../../../stdlib/text/native/operations.h#L232) |
| [trim.meo:33](../../../stdlib/text/src/text/trim.meo#L33) | `extern "C" atomic_safe c_out string meo_text_trim_prefix(c_in string v_receiver, c_in string v_prefix);` | [text/operations.h](../../../stdlib/text/native/operations.h#L173) |
| [trim.meo:39](../../../stdlib/text/src/text/trim.meo#L39) | `extern "C" atomic_safe c_out string meo_text_trim_suffix(c_in string v_receiver, c_in string v_suffix);` | [text/operations.h](../../../stdlib/text/native/operations.h#L180) |

## textcase

No public entries or Meo externs. Twelve private C entry points are declared by text. See the Unicode selection table in the audit.

[Current manifest and native selection](../../../stdlib/text/meo.toml)
