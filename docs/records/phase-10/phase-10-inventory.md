# Phase 10.1 source inventory

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

Frozen at 940f92b, revision 45. [Boundary audit](phase-10-native-audit.md) covers metadata-only operations, callback contracts and test evidence. Links point to the original source lines, with [Unicode paths updated for revision 46](phase-10-unicode.md). Use the frozen tree when files move.

The first table for each package lists public declarations and accessible class members. Entries beginning with an underscore are private. Class fields and exception layouts are defined at the linked declaration. The final column includes package-local externs reached through helper calls, including release callbacks and conditional paths. It is a conservative union across overloads. Follow cross-package calls through the target table. Native entry tables give the exact private declarations and provider headers.

Unless marked as a wait, calls are synchronous and can still block. A mutable NativeBuffer is borrowed for writing and a const one for reading. Native C input views expire at the end of the call. A c_out sink returns a tracked managed string, c_inout updates scoped storage and c_owned acquires a single owner. Release callbacks accompany acquisition. All paths retain V1 allocation and cleanup rules.

## console

ConsoleError, optional EOF and confirmed write counts. Async jobs retain private staging until acknowledgement. Print uses template formatting. UTF-8 conversion goes through [text](#text).

[Manifest and native selection](../../../stdlib/console/vo4.toml)

| Source | Declaration | Effect | Local C targets |
| --- | --- | --- | --- |
| [api.vo4:5](../../../stdlib/console/src/console/api.vo4#L5) | `public exception ConsoleError` | type | see layout |
| [api.vo4:25](../../../stdlib/console/src/console/api.vo4#L25) | `public string? readLine()` | sync | vo4ConsoleBegin, vo4ConsoleEnd, vo4ConsoleRead |
| [api.vo4:68](../../../stdlib/console/src/console/api.vo4#L68) | `public string? readLineAsync()` | may suspend | vo4ConsoleArm, vo4ConsoleCommit, vo4ConsoleCreate, vo4ConsoleDrop, vo4ConsoleTake |
| [api.vo4:102](../../../stdlib/console/src/console/api.vo4#L102) | `public void write(string v_text)` | sync | vo4ConsoleWrite, vo4ConsoleWritten |
| [api.vo4:106](../../../stdlib/console/src/console/api.vo4#L106) | `public void writeError(string v_text)` | sync | vo4ConsoleWrite, vo4ConsoleWritten |
| [api.vo4:110](../../../stdlib/console/src/console/api.vo4#L110) | `public void print<T : value>(T? v_value)` | sync | vo4ConsoleWrite, vo4ConsoleWritten |
| [api.vo4:125](../../../stdlib/console/src/console/api.vo4#L125) | `public void writeAsync(string v_text)` | may suspend | vo4ConsoleArm, vo4ConsoleCreate, vo4ConsoleDrop, vo4ConsoleProgress, vo4ConsoleStage |
| [api.vo4:129](../../../stdlib/console/src/console/api.vo4#L129) | `public void writeErrorAsync(string v_text)` | may suspend | vo4ConsoleArm, vo4ConsoleCreate, vo4ConsoleDrop, vo4ConsoleProgress, vo4ConsoleStage |
| [api.vo4:133](../../../stdlib/console/src/console/api.vo4#L133) | `public void printAsync<T : value>(T? v_value)` | may suspend | vo4ConsoleArm, vo4ConsoleCreate, vo4ConsoleDrop, vo4ConsoleProgress, vo4ConsoleStage |

| Private declaration | C interface | Native provider |
| --- | --- | --- |
| [api.vo4:11](../../../stdlib/console/src/console/api.vo4#L11) | `extern "C" atomic_safe int64 vo4ConsoleRead(nativebuffer v_bytes, int64 v_start, int64 v_size, nativebuffer v_state);` | [console/console.h](../../../stdlib/console/native/console.h#L354) |
| [api.vo4:12](../../../stdlib/console/src/console/api.vo4#L12) | `extern "C" atomic_safe int64 vo4ConsoleWrite(nativebuffer v_bytes, int64 v_size, int64 v_capacity, int64 v_stream);` | [console/console.h](../../../stdlib/console/native/console.h#L195) |
| [api.vo4:13](../../../stdlib/console/src/console/api.vo4#L13) | `extern "C" atomic_safe int64 vo4ConsoleWritten(const nativebuffer v_bytes, int64 v_capacity);` | [console/console.h](../../../stdlib/console/native/console.h#L202) |
| [api.vo4:15](../../../stdlib/console/src/console/api.vo4#L15) | `extern "C" atomic_safe int64 vo4ConsoleBegin(nativebuffer v_state);` | [console/console.h](../../../stdlib/console/native/console.h#L220) |
| [api.vo4:16](../../../stdlib/console/src/console/api.vo4#L16) | `extern "C" atomic_safe void vo4ConsoleEnd(nativebuffer v_state);` | [console/console.h](../../../stdlib/console/native/console.h#L231) |
| [api.vo4:17](../../../stdlib/console/src/console/api.vo4#L17) | `extern "C" atomic_safe c_owned uint8 vo4ConsoleCreate();` | [console/console.h](../../../stdlib/console/native/console.h#L528) |
| [api.vo4:18](../../../stdlib/console/src/console/api.vo4#L18) | `extern "C" atomic_safe void vo4ConsoleDrop(c_inout uint8 v_job);` | [console/console.h](../../../stdlib/console/native/console.h#L533) |
| [api.vo4:19](../../../stdlib/console/src/console/api.vo4#L19) | `extern "C" atomic_safe void vo4ConsoleStage(nativeresource v_job, const nativebuffer v_data, int64 v_size, int64 v_stream);` | [console/console.h](../../../stdlib/console/native/console.h#L541) |
| [api.vo4:20](../../../stdlib/console/src/console/api.vo4#L20) | `extern "C" int64 vo4ConsoleArm(c_inout uint8 v_job, uint64 v_id);` | [console/console.h](../../../stdlib/console/native/console.h#L555) |
| [api.vo4:21](../../../stdlib/console/src/console/api.vo4#L21) | `extern "C" atomic_safe int64 vo4ConsoleProgress(nativeresource v_job);` | [console/console.h](../../../stdlib/console/native/console.h#L598) |
| [api.vo4:22](../../../stdlib/console/src/console/api.vo4#L22) | `extern "C" atomic_safe int64 vo4ConsoleTake(nativeresource v_job, nativebuffer v_data, int64 v_size);` | [console/console.h](../../../stdlib/console/native/console.h#L601) |
| [api.vo4:23](../../../stdlib/console/src/console/api.vo4#L23) | `extern "C" atomic_safe void vo4ConsoleCommit(nativeresource v_job);` | [console/console.h](../../../stdlib/console/native/console.h#L610) |

## filesystem

FileError retains the primary and close errors. Reads and writes borrow buffers, listing appends to caller storage and text operations stage managed output. Async reads use a scoped worker. UTF-8 conversion goes through [text](#text).

[Manifest and native selection](../../../stdlib/filesystem/vo4.toml)

| Source | Declaration | Effect | Local C targets |
| --- | --- | --- | --- |
| [api.vo4:5](../../../stdlib/filesystem/src/filesystem/api.vo4#L5) | `public exception FileError` | type | see layout |
| [api.vo4:12](../../../stdlib/filesystem/src/filesystem/api.vo4#L12) | `public enum PathKind` | type | see layout |
| [api.vo4:14](../../../stdlib/filesystem/src/filesystem/api.vo4#L14) | `public struct FileInfo` | type | see layout |
| [api.vo4:79](../../../stdlib/filesystem/src/filesystem/api.vo4#L79) | `public int64 readAt(string v_path, NativeBuffer s_buffer, int64 v_offset)` | sync | vo4FsField, vo4FsRead |
| [api.vo4:89](../../../stdlib/filesystem/src/filesystem/api.vo4#L89) | `public int64 writeAt(string v_path, const NativeBuffer s_buffer, int64 v_length, int64 v_offset)` | sync | vo4FsField, vo4FsWrite |
| [api.vo4:99](../../../stdlib/filesystem/src/filesystem/api.vo4#L99) | `public void createFile(string v_path)` | sync | vo4FsCreate, vo4FsField |
| [api.vo4:107](../../../stdlib/filesystem/src/filesystem/api.vo4#L107) | `public void truncateFile(string v_path, int64 v_length)` | sync | vo4FsField, vo4FsTruncate |
| [api.vo4:115](../../../stdlib/filesystem/src/filesystem/api.vo4#L115) | `public FileInfo info(string v_path)` | sync | vo4FsField, vo4FsInfo |
| [api.vo4:138](../../../stdlib/filesystem/src/filesystem/api.vo4#L138) | `public string readText(string v_path)` | sync | vo4FsCloseText, vo4FsEncodingCode, vo4FsField, vo4FsFill, vo4FsOpenText |
| [api.vo4:142](../../../stdlib/filesystem/src/filesystem/api.vo4#L142) | `public string readText(string v_path, int64 v_maxBytes)` | sync | vo4FsCloseText, vo4FsEncodingCode, vo4FsField, vo4FsFill, vo4FsOpenText |
| [api.vo4:205](../../../stdlib/filesystem/src/filesystem/api.vo4#L205) | `public void writeText(string v_path, string v_text)` | sync | vo4FsField, vo4FsSaveSpace, vo4FsSaveText, vo4FsWriteText |
| [api.vo4:206](../../../stdlib/filesystem/src/filesystem/api.vo4#L206) | `public void saveText(string v_path, string v_text)` | sync | vo4FsField, vo4FsSaveSpace, vo4FsSaveText, vo4FsWriteText |
| [api.vo4:222](../../../stdlib/filesystem/src/filesystem/api.vo4#L222) | `public void createDirectory(string v_path)` | sync | vo4FsField, vo4FsPath |
| [api.vo4:223](../../../stdlib/filesystem/src/filesystem/api.vo4#L223) | `public void removeFile(string v_path)` | sync | vo4FsField, vo4FsPath |
| [api.vo4:224](../../../stdlib/filesystem/src/filesystem/api.vo4#L224) | `public void removeDirectory(string v_path)` | sync | vo4FsField, vo4FsPath |
| [api.vo4:226](../../../stdlib/filesystem/src/filesystem/api.vo4#L226) | `public void rename(string v_source, string v_destination)` | sync | vo4FsField, vo4FsRename |
| [api.vo4:236](../../../stdlib/filesystem/src/filesystem/api.vo4#L236) | `public void listDirectory(string v_path, List<string> s_names, int64 v_maxEntries, int64 v_maxBytes)` | sync | vo4FsDirClose, vo4FsDirOpen, vo4FsField, vo4FsNext |
| [api.vo4:300](../../../stdlib/filesystem/src/filesystem/api.vo4#L300) | `public string readTextAsync(string v_path)` | may suspend | vo4FsBusyCode, vo4FsEncodingCode, vo4FsField, vo4FsSetLimit, vo4FsWorker |
| [api.vo4:304](../../../stdlib/filesystem/src/filesystem/api.vo4#L304) | `public string readTextAsync(string v_path, int64 v_maxBytes)` | may suspend | vo4FsBusyCode, vo4FsEncodingCode, vo4FsField, vo4FsSetLimit, vo4FsWorker |

| Private declaration | C interface | Native provider |
| --- | --- | --- |
| [api.vo4:20](../../../stdlib/filesystem/src/filesystem/api.vo4#L20) | `extern "C" atomic_safe int64 vo4FsField(const nativebuffer v_state, int64 v_index);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L344) |
| [api.vo4:21](../../../stdlib/filesystem/src/filesystem/api.vo4#L21) | `extern "C" atomic_safe int64 vo4FsRead(nativebuffer v_state, int64 v_n, nativebuffer v_out, int64 v_capacity, int64 v_offset);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L352) |
| [api.vo4:22](../../../stdlib/filesystem/src/filesystem/api.vo4#L22) | `extern "C" atomic_safe int64 vo4FsWrite(nativebuffer v_state, int64 v_n, const nativebuffer v_in, int64 v_capacity, int64 v_length, int64 v_offset);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L358) |
| [api.vo4:23](../../../stdlib/filesystem/src/filesystem/api.vo4#L23) | `extern "C" atomic_safe int64 vo4FsCreate(nativebuffer v_state, int64 v_n);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L365) |
| [api.vo4:24](../../../stdlib/filesystem/src/filesystem/api.vo4#L24) | `extern "C" atomic_safe int64 vo4FsTruncate(nativebuffer v_state, int64 v_n, int64 v_length);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L371) |
| [api.vo4:25](../../../stdlib/filesystem/src/filesystem/api.vo4#L25) | `extern "C" atomic_safe int64 vo4FsInfo(nativebuffer v_state, int64 v_n);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L377) |
| [api.vo4:130](../../../stdlib/filesystem/src/filesystem/api.vo4#L130) | `extern "C" atomic_safe NativePtr vo4FsOpenText(nativebuffer v_state, int64 v_n, int64 v_limit);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L667) |
| [api.vo4:131](../../../stdlib/filesystem/src/filesystem/api.vo4#L131) | `extern "C" atomic_safe c_int vo4FsCloseText(c_release_if_nonzero NativePtr v_file);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L671) |
| [api.vo4:132](../../../stdlib/filesystem/src/filesystem/api.vo4#L132) | `extern "C" atomic_safe int64 vo4FsFill(nativeresource v_file, nativebuffer v_state, nativebuffer v_out, int64 v_start, int64 v_end, int64 v_limit);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L717) |
| [api.vo4:133](../../../stdlib/filesystem/src/filesystem/api.vo4#L133) | `extern "C" atomic_safe int64 vo4FsEncodingCode();` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L683) |
| [api.vo4:134](../../../stdlib/filesystem/src/filesystem/api.vo4#L134) | `extern "C" atomic_safe int64 vo4FsWriteText(nativebuffer v_state, int64 v_n, const nativebuffer v_data, int64 v_size);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L749) |
| [api.vo4:135](../../../stdlib/filesystem/src/filesystem/api.vo4#L135) | `extern "C" atomic_safe int64 vo4FsSaveSpace(nativebuffer v_state, int64 v_n);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L831) |
| [api.vo4:136](../../../stdlib/filesystem/src/filesystem/api.vo4#L136) | `extern "C" atomic_safe int64 vo4FsSaveText(nativebuffer v_state, int64 v_n, const nativebuffer v_data, int64 v_size, nativebuffer v_work, int64 v_space);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L851) |
| [api.vo4:208](../../../stdlib/filesystem/src/filesystem/api.vo4#L208) | `extern "C" atomic_safe int64 vo4FsPath(nativebuffer v_state, int64 v_n, int64 v_action);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L963) |
| [api.vo4:209](../../../stdlib/filesystem/src/filesystem/api.vo4#L209) | `extern "C" atomic_safe int64 vo4FsRename(nativebuffer v_state, int64 v_n, nativebuffer v_target, int64 v_m);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L984) |
| [api.vo4:210](../../../stdlib/filesystem/src/filesystem/api.vo4#L210) | `extern "C" atomic_safe NativePtr vo4FsDirOpen(nativebuffer v_state, int64 v_n, nativebuffer v_entry, int64 v_count, int64 v_bytes);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L1024) |
| [api.vo4:211](../../../stdlib/filesystem/src/filesystem/api.vo4#L211) | `extern "C" atomic_safe c_int vo4FsDirClose(c_release_if_nonzero NativePtr v_search);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L1063) |
| [api.vo4:212](../../../stdlib/filesystem/src/filesystem/api.vo4#L212) | `extern "C" atomic_safe int64 vo4FsNext(nativeresource v_search, nativebuffer v_state, nativebuffer v_entry, int64 v_first, int64 v_count, int64 v_bytes);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L1071) |
| [api.vo4:270](../../../stdlib/filesystem/src/filesystem/api.vo4#L270) | `extern "C" int64 vo4FsWorker(c_inout uint8 v_state, int64 v_size, NativePtr v_sink);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L1135) |
| [api.vo4:271](../../../stdlib/filesystem/src/filesystem/api.vo4#L271) | `extern "C" atomic_safe int64 vo4FsBusyCode();` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L1128) |
| [api.vo4:272](../../../stdlib/filesystem/src/filesystem/api.vo4#L272) | `extern "C" atomic_safe int64 vo4FsSetLimit(nativebuffer v_state, int64 v_size, int64 v_limit);` | [filesystem/filesystem.h](../../../stdlib/filesystem/native/filesystem.h#L1129) |

## process

ProcessError maps startup, argument, child and wait failures. ChildProcess owns one native child. waitAsync retains a watch through disarm. Argument encoding and decoding use [text](#text).

[Manifest and native selection](../../../stdlib/process/vo4.toml)

| Source | Declaration | Effect | Local C targets |
| --- | --- | --- | --- |
| [api.vo4:5](../../../stdlib/process/src/process/api.vo4#L5) | `public flags StreamReady` | type | see layout |
| [api.vo4:7](../../../stdlib/process/src/process/api.vo4#L7) | `public exception ProcessError` | type | see layout |
| [api.vo4:55](../../../stdlib/process/src/process/api.vo4#L55) | `public int64 argumentCount()` | sync | vo4ProcessCount, vo4ProcessEncodingError |
| [api.vo4:59](../../../stdlib/process/src/process/api.vo4#L59) | `public string? argumentAt(int64 v_index)` | sync | vo4ProcessArgument, vo4ProcessEncodingError |
| [api.vo4:63](../../../stdlib/process/src/process/api.vo4#L63) | `public void setExitCode(int64 v_code)` | sync | vo4ProcessExit |
| [api.vo4:107](../../../stdlib/process/src/process/api.vo4#L107) | `public class ChildProcess` | type | see layout |
| [api.vo4:110](../../../stdlib/process/src/process/api.vo4#L110) | `ChildProcess / constructor(string v_executable, List<string> w_arguments)` | sync | vo4ChildCreate, vo4ChildDrop, vo4ChildStart |
| [api.vo4:140](../../../stdlib/process/src/process/api.vo4#L140) | `ChildProcess / bool closeStdin()` | sync | vo4ChildCloseInput |
| [api.vo4:144](../../../stdlib/process/src/process/api.vo4#L144) | `ChildProcess / int64? exitCode()` | sync | vo4ChildExit |
| [api.vo4:151](../../../stdlib/process/src/process/api.vo4#L151) | `ChildProcess / int64 readStdout(NativeBuffer s_data, int64 v_offset, int64 v_length)` | sync | vo4ChildRead |
| [api.vo4:155](../../../stdlib/process/src/process/api.vo4#L155) | `ChildProcess / int64 readStderr(NativeBuffer s_data, int64 v_offset, int64 v_length)` | sync | vo4ChildRead |
| [api.vo4:159](../../../stdlib/process/src/process/api.vo4#L159) | `ChildProcess / int64 writeStdin(const NativeBuffer s_data, int64 v_offset, int64 v_length)` | sync | vo4ChildWrite |
| [api.vo4:164](../../../stdlib/process/src/process/api.vo4#L164) | `ChildProcess / StreamReady waitAsync(StreamReady v_interests, int64 v_timeout)` | may suspend | vo4ChildClock, vo4ChildWait, vo4WatchArm, vo4WatchCreate, vo4WatchDrop, vo4WatchPrepare |
| [api.vo4:192](../../../stdlib/process/src/process/api.vo4#L192) | `ChildProcess / StreamReady wait(StreamReady v_interests, int64 v_timeout)` | sync | vo4ChildWait |

| Private declaration | C interface | Native provider |
| --- | --- | --- |
| [api.vo4:12](../../../stdlib/process/src/process/api.vo4#L12) | `extern "C" atomic_safe int64 vo4ProcessArgument(int64 v_index, nativebuffer v_bytes, int64 v_capacity);` | [process/process.h](../../../stdlib/process/native/process.h#L49) |
| [api.vo4:13](../../../stdlib/process/src/process/api.vo4#L13) | `extern "C" atomic_safe int64 vo4ProcessCount();` | [process/process.h](../../../stdlib/process/native/process.h#L79) |
| [api.vo4:14](../../../stdlib/process/src/process/api.vo4#L14) | `extern "C" atomic_safe int64 vo4ProcessEncodingError();` | [process/process.h](../../../stdlib/process/native/process.h#L84) |
| [api.vo4:15](../../../stdlib/process/src/process/api.vo4#L15) | `extern "C" atomic_safe void vo4ProcessExit(uint32 v_code);` | [process/process.h](../../../stdlib/process/native/process.h#L9) |
| [api.vo4:68](../../../stdlib/process/src/process/api.vo4#L68) | `extern "C" atomic_safe c_owned uint8 vo4ChildCreate();` | [process/process.h](../../../stdlib/process/native/process.h#L1463) |
| [api.vo4:69](../../../stdlib/process/src/process/api.vo4#L69) | `extern "C" atomic_safe void vo4ChildDrop(c_inout uint8 v_handle);` | [process/process.h](../../../stdlib/process/native/process.h#L1472) |
| [api.vo4:70](../../../stdlib/process/src/process/api.vo4#L70) | `extern "C" atomic_safe int64 vo4ChildStart(nativeresource v_child, const nativebuffer v_data, int64 v_size, int64 v_count);` | [process/process.h](../../../stdlib/process/native/process.h#L1482) |
| [api.vo4:71](../../../stdlib/process/src/process/api.vo4#L71) | `extern "C" atomic_safe int64 vo4ChildRead(nativeresource v_child, int64 v_stream, nativebuffer v_data, int64 v_size, int64 v_offset, int64 v_length);` | [process/process.h](../../../stdlib/process/native/process.h#L1513) |
| [api.vo4:72](../../../stdlib/process/src/process/api.vo4#L72) | `extern "C" atomic_safe int64 vo4ChildWrite(nativeresource v_child, const nativebuffer v_data, int64 v_size, int64 v_offset, int64 v_length);` | [process/process.h](../../../stdlib/process/native/process.h#L1518) |
| [api.vo4:73](../../../stdlib/process/src/process/api.vo4#L73) | `extern "C" atomic_safe int64 vo4ChildCloseInput(nativeresource v_child);` | [process/process.h](../../../stdlib/process/native/process.h#L1522) |
| [api.vo4:74](../../../stdlib/process/src/process/api.vo4#L74) | `extern "C" atomic_safe int64 vo4ChildExit(nativeresource v_child);` | [process/process.h](../../../stdlib/process/native/process.h#L1526) |
| [api.vo4:75](../../../stdlib/process/src/process/api.vo4#L75) | `extern "C" atomic_safe int64 vo4ChildClock();` | [process/process.h](../../../stdlib/process/native/process.h#L1353) |
| [api.vo4:76](../../../stdlib/process/src/process/api.vo4#L76) | `extern "C" atomic_safe c_owned uint8 vo4WatchCreate();` | [process/process.h](../../../stdlib/process/native/process.h#L1405) |
| [api.vo4:77](../../../stdlib/process/src/process/api.vo4#L77) | `extern "C" atomic_safe void vo4WatchDrop(c_inout uint8 v_watch);` | [process/process.h](../../../stdlib/process/native/process.h#L1410) |
| [api.vo4:78](../../../stdlib/process/src/process/api.vo4#L78) | `extern "C" atomic_safe int64 vo4WatchPrepare(nativeresource v_watch, nativeresource v_child, int64 v_mask);` | [process/process.h](../../../stdlib/process/native/process.h#L1416) |
| [api.vo4:79](../../../stdlib/process/src/process/api.vo4#L79) | `extern "C" int64 vo4WatchArm(c_inout uint8 v_watch, uint64 v_id);` | [process/process.h](../../../stdlib/process/native/process.h#L1436) |
| [api.vo4:80](../../../stdlib/process/src/process/api.vo4#L80) | `extern "C" int64 vo4ChildWait(nativeresource v_child, int64 v_mask, int64 v_timeout);` | [process/process.h](../../../stdlib/process/native/process.h#L1530) |

## native

NativeStringError carries a reason and offset. Utf8Decoder owns its pending tail. Decoded strings are independent. Bounded conversions are described in the audit.

[Manifest and native selection](../../../stdlib/native/vo4.toml)

| Source | Declaration | Effect | Local C targets |
| --- | --- | --- | --- |
| [api.vo4:3](../../../stdlib/native/src/native/api.vo4#L3) | `public exception NativeStringError` | type | see layout |
| [native.vo4:13](../../../stdlib/native/src/native/native.vo4#L13) | `public class Utf8Decoder` | type | see layout |
| [native.vo4:35](../../../stdlib/native/src/native/native.vo4#L35) | `Utf8Decoder / string decode(const NativeBuffer s_data, int64 v_offset, int64 v_length)` | sync | vo4StreamAppend, vo4StreamPrefix |
| [native.vo4:68](../../../stdlib/native/src/native/native.vo4#L68) | `Utf8Decoder / void finish()` | sync | Vo4 or storage API |

| Private declaration | C interface | Native provider |
| --- | --- | --- |
| [native.vo4:3](../../../stdlib/native/src/native/native.vo4#L3) | `extern "C" atomic_safe int64 vo4StreamPrefix(const nativebuffer v_data, int64 v_size, int64 v_start, int64 v_length);` | [native/stream.h](../../../stdlib/native/native/stream.h#L10) |
| [native.vo4:4](../../../stdlib/native/src/native/native.vo4#L4) | `extern "C" atomic_safe void vo4StreamAppend(nativebuffer v_out, int64 v_size, const nativebuffer v_in, int64 v_start, int64 v_length);` | [native/stream.h](../../../stdlib/native/native/stream.h#L38) |

## net

NetworkError is constructed by the private raiseRuntimeError adapter. The two owners and eight operations are manifest declarations detailed in the audit.

[Manifest and native selection](../../../stdlib/net/vo4.toml). For the two owners and eight operations added to source after this inventory, see [revision 47](phase-10-tcp-source.md).

| Source | Declaration | Effect | Local C targets |
| --- | --- | --- | --- |
| [api.vo4:3](../../../stdlib/net/src/net/api.vo4#L3) | `public exception NetworkError` | type | see layout |

## text

String results are managed. Scalar queries return values. Failed tryParse calls return null and strict parsing throws ConversionError. UTF-8 access uses NativeStringError. V1 range and invalid argument rules still apply. Private formatter, template and join roles are selected through default-bindings.toml.

[Manifest and native selection](../../../stdlib/text/vo4.toml)

| Source | Declaration | Effect | Local C targets |
| --- | --- | --- | --- |
| [api.vo4:5](../../../stdlib/text/src/text/api.vo4#L5) | `public string decodeUtf8(const NativeBuffer s_bytes, int64 v_offset, int64 v_length)` | sync | Vo4 or storage API |
| [api.vo4:9](../../../stdlib/text/src/text/api.vo4#L9) | `public int64 encodeUtf8(string v_text, NativeBuffer s_bytes, int64 v_offset)` | sync | Vo4 or storage API |
| [case.vo4:5](../../../stdlib/text/src/text/case.vo4#L5) | `public string toLower(string v_receiver)` | sync | vo_text_to_lower |
| [case.vo4:11](../../../stdlib/text/src/text/case.vo4#L11) | `public string toUpper(string v_receiver)` | sync | vo_text_to_upper |
| [case.vo4:17](../../../stdlib/text/src/text/case.vo4#L17) | `public string toTitle(string v_receiver)` | sync | vo_text_to_title |
| [case.vo4:23](../../../stdlib/text/src/text/case.vo4#L23) | `public string toLowerLocale(string v_receiver, string v_locale)` | sync | vo_text_lower_locale |
| [case.vo4:29](../../../stdlib/text/src/text/case.vo4#L29) | `public string toUpperLocale(string v_receiver, string v_locale)` | sync | vo_text_upper_locale |
| [case.vo4:35](../../../stdlib/text/src/text/case.vo4#L35) | `public string toTitleWords(string v_receiver)` | sync | vo_text_title_words |
| [case.vo4:41](../../../stdlib/text/src/text/case.vo4#L41) | `public string toTitleWordsLocale(string v_receiver, string v_locale)` | sync | vo_text_title_words_locale |
| [case.vo4:47](../../../stdlib/text/src/text/case.vo4#L47) | `public bool equalFold(string v_receiver, string v_other)` | sync | vo_text_equal_fold |
| [normalization.vo4:5](../../../stdlib/text/src/text/normalization.vo4#L5) | `public string normalizeNFC(string v_receiver)` | sync | vo_text_nfc |
| [normalization.vo4:11](../../../stdlib/text/src/text/normalization.vo4#L11) | `public string normalizeNFD(string v_receiver)` | sync | vo_text_nfd |
| [normalization.vo4:17](../../../stdlib/text/src/text/normalization.vo4#L17) | `public string normalizeNFKC(string v_receiver)` | sync | vo_text_nfkc |
| [normalization.vo4:23](../../../stdlib/text/src/text/normalization.vo4#L23) | `public string normalizeNFKD(string v_receiver)` | sync | vo_text_nfkd |
| [parse_float.vo4:5](../../../stdlib/text/src/text/parse_float.vo4#L5) | `public float32 parseFloat32(string v_receiver)` | sync | vo_text_try_parse_float32 |
| [parse_float.vo4:9](../../../stdlib/text/src/text/parse_float.vo4#L9) | `public float32? tryParseFloat32(string v_receiver)` | sync | vo_text_try_parse_float32 |
| [parse_float.vo4:20](../../../stdlib/text/src/text/parse_float.vo4#L20) | `public float64 parseFloat64(string v_receiver)` | sync | vo_text_try_parse_float64 |
| [parse_float.vo4:24](../../../stdlib/text/src/text/parse_float.vo4#L24) | `public float64? tryParseFloat64(string v_receiver)` | sync | vo_text_try_parse_float64 |
| [parse_integer.vo4:5](../../../stdlib/text/src/text/parse_integer.vo4#L5) | `public int8 parseInt8(string v_receiver)` | sync | vo_text_try_parse_int64 |
| [parse_integer.vo4:9](../../../stdlib/text/src/text/parse_integer.vo4#L9) | `public int8? tryParseInt8(string v_receiver)` | sync | vo_text_try_parse_int64 |
| [parse_integer.vo4:18](../../../stdlib/text/src/text/parse_integer.vo4#L18) | `public int16 parseInt16(string v_receiver)` | sync | vo_text_try_parse_int64 |
| [parse_integer.vo4:22](../../../stdlib/text/src/text/parse_integer.vo4#L22) | `public int16? tryParseInt16(string v_receiver)` | sync | vo_text_try_parse_int64 |
| [parse_integer.vo4:31](../../../stdlib/text/src/text/parse_integer.vo4#L31) | `public int32 parseInt32(string v_receiver)` | sync | vo_text_try_parse_int64 |
| [parse_integer.vo4:35](../../../stdlib/text/src/text/parse_integer.vo4#L35) | `public int32? tryParseInt32(string v_receiver)` | sync | vo_text_try_parse_int64 |
| [parse_integer.vo4:44](../../../stdlib/text/src/text/parse_integer.vo4#L44) | `public int64 parseInt64(string v_receiver)` | sync | vo_text_try_parse_int64 |
| [parse_integer.vo4:48](../../../stdlib/text/src/text/parse_integer.vo4#L48) | `public int64? tryParseInt64(string v_receiver)` | sync | vo_text_try_parse_int64 |
| [parse_integer.vo4:57](../../../stdlib/text/src/text/parse_integer.vo4#L57) | `public uint8 parseUInt8(string v_receiver)` | sync | vo_text_try_parse_int64 |
| [parse_integer.vo4:61](../../../stdlib/text/src/text/parse_integer.vo4#L61) | `public uint8? tryParseUInt8(string v_receiver)` | sync | vo_text_try_parse_int64 |
| [parse_integer.vo4:70](../../../stdlib/text/src/text/parse_integer.vo4#L70) | `public uint16 parseUInt16(string v_receiver)` | sync | vo_text_try_parse_int64 |
| [parse_integer.vo4:74](../../../stdlib/text/src/text/parse_integer.vo4#L74) | `public uint16? tryParseUInt16(string v_receiver)` | sync | vo_text_try_parse_int64 |
| [parse_integer.vo4:83](../../../stdlib/text/src/text/parse_integer.vo4#L83) | `public uint32 parseUInt32(string v_receiver)` | sync | vo_text_try_parse_int64 |
| [parse_integer.vo4:87](../../../stdlib/text/src/text/parse_integer.vo4#L87) | `public uint32? tryParseUInt32(string v_receiver)` | sync | vo_text_try_parse_int64 |
| [parse_integer.vo4:98](../../../stdlib/text/src/text/parse_integer.vo4#L98) | `public uint64 parseUInt64(string v_receiver)` | sync | vo_text_try_parse_uint64 |
| [parse_integer.vo4:102](../../../stdlib/text/src/text/parse_integer.vo4#L102) | `public uint64? tryParseUInt64(string v_receiver)` | sync | vo_text_try_parse_uint64 |
| [parse_scalar.vo4:5](../../../stdlib/text/src/text/parse_scalar.vo4#L5) | `public bool parseBool(string v_receiver)` | sync | vo_text_try_parse_bool |
| [parse_scalar.vo4:9](../../../stdlib/text/src/text/parse_scalar.vo4#L9) | `public bool? tryParseBool(string v_receiver)` | sync | vo_text_try_parse_bool |
| [parse_scalar.vo4:20](../../../stdlib/text/src/text/parse_scalar.vo4#L20) | `public char4 parseChar4(string v_receiver)` | sync | vo_text_try_parse_char4 |
| [parse_scalar.vo4:24](../../../stdlib/text/src/text/parse_scalar.vo4#L24) | `public char4? tryParseChar4(string v_receiver)` | sync | vo_text_try_parse_char4 |
| [search.vo4:5](../../../stdlib/text/src/text/search.vo4#L5) | `public bool contains(string v_receiver, string v_pattern)` | sync | vo_text_contains |
| [search.vo4:11](../../../stdlib/text/src/text/search.vo4#L11) | `public bool containsAny(string v_receiver, string v_chars)` | sync | vo_text_contains_any |
| [search.vo4:17](../../../stdlib/text/src/text/search.vo4#L17) | `public bool containsRune(string v_receiver, int64 v_rune)` | sync | vo_text_contains_rune |
| [search.vo4:23](../../../stdlib/text/src/text/search.vo4#L23) | `public int64 count(string v_receiver, string v_part)` | sync | vo_text_count |
| [search.vo4:29](../../../stdlib/text/src/text/search.vo4#L29) | `public int64 codePointCount(string v_receiver)` | sync | vo_text_code_point_count |
| [search.vo4:35](../../../stdlib/text/src/text/search.vo4#L35) | `public int64 indexOf(string v_receiver, string v_part)` | sync | vo_text_index_of |
| [search.vo4:41](../../../stdlib/text/src/text/search.vo4#L41) | `public int64 lastIndexOf(string v_receiver, string v_part)` | sync | vo_text_last_index_of |
| [search.vo4:47](../../../stdlib/text/src/text/search.vo4#L47) | `public bool startsWith(string v_receiver, string v_prefix)` | sync | vo_text_starts_with |
| [search.vo4:53](../../../stdlib/text/src/text/search.vo4#L53) | `public bool endsWith(string v_receiver, string v_suffix)` | sync | vo_text_ends_with |
| [search.vo4:59](../../../stdlib/text/src/text/search.vo4#L59) | `public int64 compare(string v_receiver, string v_other)` | sync | vo_text_compare |
| [transform.vo4:5](../../../stdlib/text/src/text/transform.vo4#L5) | `public string repeat(string v_receiver, int64 v_count)` | sync | vo_text_repeat |
| [transform.vo4:11](../../../stdlib/text/src/text/transform.vo4#L11) | `public string replace(string v_receiver, string v_pattern, string v_replacement, int64 v_limit)` | sync | vo_text_replace_matches |
| [transform.vo4:17](../../../stdlib/text/src/text/transform.vo4#L17) | `public string replaceAll(string v_receiver, string v_pattern, string v_replacement)` | sync | vo_text_replace_all |
| [transform.vo4:23](../../../stdlib/text/src/text/transform.vo4#L23) | `public string slice(string v_receiver, int64 v_start, int64 v_end)` | sync | vo_text_slice |
| [trim.vo4:5](../../../stdlib/text/src/text/trim.vo4#L5) | `public string trim(string v_receiver)` | sync | vo_text_trim_into |
| [trim.vo4:11](../../../stdlib/text/src/text/trim.vo4#L11) | `public string trimSpace(string v_receiver)` | sync | vo_text_trim_space |
| [trim.vo4:17](../../../stdlib/text/src/text/trim.vo4#L17) | `public string trimChars(string v_receiver, string v_chars)` | sync | vo_text_trim_chars |
| [trim.vo4:23](../../../stdlib/text/src/text/trim.vo4#L23) | `public string trimLeft(string v_receiver, string v_chars)` | sync | vo_text_trim_left |
| [trim.vo4:29](../../../stdlib/text/src/text/trim.vo4#L29) | `public string trimRight(string v_receiver, string v_chars)` | sync | vo_text_trim_right |
| [trim.vo4:35](../../../stdlib/text/src/text/trim.vo4#L35) | `public string trimPrefix(string v_receiver, string v_prefix)` | sync | vo_text_trim_prefix |
| [trim.vo4:41](../../../stdlib/text/src/text/trim.vo4#L41) | `public string trimSuffix(string v_receiver, string v_suffix)` | sync | vo_text_trim_suffix |

| Private declaration | C interface | Native provider |
| --- | --- | --- |
| [case.vo4:3](../../../stdlib/text/src/text/case.vo4#L3) | `extern "C" atomic_safe c_out string vo_text_to_lower(c_in string v_receiver);` | [textcase/unicode_case.h](../../../stdlib/text/native/unicode/unicode_case.h#L82) |
| [case.vo4:9](../../../stdlib/text/src/text/case.vo4#L9) | `extern "C" atomic_safe c_out string vo_text_to_upper(c_in string v_receiver);` | [textcase/unicode_case.h](../../../stdlib/text/native/unicode/unicode_case.h#L86) |
| [case.vo4:15](../../../stdlib/text/src/text/case.vo4#L15) | `extern "C" atomic_safe c_out string vo_text_to_title(c_in string v_receiver);` | [textcase/unicode_case.h](../../../stdlib/text/native/unicode/unicode_case.h#L90) |
| [case.vo4:21](../../../stdlib/text/src/text/case.vo4#L21) | `extern "C" atomic_safe c_out string vo_text_lower_locale(c_in string v_receiver, c_in string v_locale);` | [textcase/locale.h](../../../stdlib/text/native/unicode/locale.h#L68) |
| [case.vo4:27](../../../stdlib/text/src/text/case.vo4#L27) | `extern "C" atomic_safe c_out string vo_text_upper_locale(c_in string v_receiver, c_in string v_locale);` | [textcase/locale.h](../../../stdlib/text/native/unicode/locale.h#L71) |
| [case.vo4:33](../../../stdlib/text/src/text/case.vo4#L33) | `extern "C" atomic_safe c_out string vo_text_title_words(c_in string v_receiver);` | [textcase/words.h](../../../stdlib/text/native/unicode/words.h#L71) |
| [case.vo4:39](../../../stdlib/text/src/text/case.vo4#L39) | `extern "C" atomic_safe c_out string vo_text_title_words_locale(c_in string v_receiver, c_in string v_locale);` | [textcase/words.h](../../../stdlib/text/native/unicode/words.h#L54) |
| [case.vo4:45](../../../stdlib/text/src/text/case.vo4#L45) | `extern "C" atomic_safe bool vo_text_equal_fold(c_in string v_receiver, c_in string v_other);` | [textcase/unicode_case.h](../../../stdlib/text/native/unicode/unicode_case.h#L113) |
| [format_float.vo4:4](../../../stdlib/text/src/text/format_float.vo4#L4) | `extern "C" atomic_safe c_out string vo_text_append_float32(float32 v_value);` | [text/floating.h](../../../stdlib/text/native/floating.h#L280) |
| [format_float.vo4:7](../../../stdlib/text/src/text/format_float.vo4#L7) | `extern "C" atomic_safe c_out string vo_text_append_float64(float64 v_value);` | [text/floating.h](../../../stdlib/text/native/floating.h#L287) |
| [format_integer.vo4:4](../../../stdlib/text/src/text/format_integer.vo4#L4) | `extern "C" atomic_safe c_out string vo_text_append_int8(int8 v_value);` | [text/integer.h](../../../stdlib/text/native/integer.h#L70) |
| [format_integer.vo4:7](../../../stdlib/text/src/text/format_integer.vo4#L7) | `extern "C" atomic_safe c_out string vo_text_append_int16(int16 v_value);` | [text/integer.h](../../../stdlib/text/native/integer.h#L77) |
| [format_integer.vo4:10](../../../stdlib/text/src/text/format_integer.vo4#L10) | `extern "C" atomic_safe c_out string vo_text_append_int32(int32 v_value);` | [text/integer.h](../../../stdlib/text/native/integer.h#L84) |
| [format_integer.vo4:13](../../../stdlib/text/src/text/format_integer.vo4#L13) | `extern "C" atomic_safe c_out string vo_text_append_int(int64 v_value);` | [text/integer.h](../../../stdlib/text/native/integer.h#L61) |
| [format_integer.vo4:16](../../../stdlib/text/src/text/format_integer.vo4#L16) | `extern "C" atomic_safe c_out string vo_text_append_uint8(uint8 v_value);` | [text/integer.h](../../../stdlib/text/native/integer.h#L91) |
| [format_integer.vo4:19](../../../stdlib/text/src/text/format_integer.vo4#L19) | `extern "C" atomic_safe c_out string vo_text_append_uint16(uint16 v_value);` | [text/integer.h](../../../stdlib/text/native/integer.h#L98) |
| [format_integer.vo4:22](../../../stdlib/text/src/text/format_integer.vo4#L22) | `extern "C" atomic_safe c_out string vo_text_append_uint32(uint32 v_value);` | [text/integer.h](../../../stdlib/text/native/integer.h#L105) |
| [format_integer.vo4:25](../../../stdlib/text/src/text/format_integer.vo4#L25) | `extern "C" atomic_safe c_out string vo_text_append_uint(uint64 v_value);` | [text/integer.h](../../../stdlib/text/native/integer.h#L54) |
| [format_scalar.vo4:4](../../../stdlib/text/src/text/format_scalar.vo4#L4) | `extern "C" atomic_safe c_out string vo_text_append_bool(bool v_value);` | [text/utilities.h](../../../stdlib/text/native/utilities.h#L4) |
| [format_scalar.vo4:7](../../../stdlib/text/src/text/format_scalar.vo4#L7) | `extern "C" atomic_safe c_out string vo_text_append_char4(char4 v_value);` | [text/utilities.h](../../../stdlib/text/native/utilities.h#L11) |
| [join.vo4:4](../../../stdlib/text/src/text/join.vo4#L4) | `extern "C" atomic_safe c_out string vo_text_join(uint64 v_view, c_in string v_separator);` | [text/join.h](../../../stdlib/text/native/join.h#L5) |
| [normalization.vo4:3](../../../stdlib/text/src/text/normalization.vo4#L3) | `extern "C" atomic_safe c_out string vo_text_nfc(c_in string v_receiver);` | [textcase/normalization.h](../../../stdlib/text/native/unicode/normalization.h#L103) |
| [normalization.vo4:9](../../../stdlib/text/src/text/normalization.vo4#L9) | `extern "C" atomic_safe c_out string vo_text_nfd(c_in string v_receiver);` | [textcase/normalization.h](../../../stdlib/text/native/unicode/normalization.h#L104) |
| [normalization.vo4:15](../../../stdlib/text/src/text/normalization.vo4#L15) | `extern "C" atomic_safe c_out string vo_text_nfkc(c_in string v_receiver);` | [textcase/normalization.h](../../../stdlib/text/native/unicode/normalization.h#L105) |
| [normalization.vo4:21](../../../stdlib/text/src/text/normalization.vo4#L21) | `extern "C" atomic_safe c_out string vo_text_nfkd(c_in string v_receiver);` | [textcase/normalization.h](../../../stdlib/text/native/unicode/normalization.h#L106) |
| [parse_float.vo4:3](../../../stdlib/text/src/text/parse_float.vo4#L3) | `extern "C" atomic_safe float32 vo_text_try_parse_float32(c_in string v_receiver, c_inout uint8 v_present);` | [text/floating.h](../../../stdlib/text/native/floating.h#L152) |
| [parse_float.vo4:18](../../../stdlib/text/src/text/parse_float.vo4#L18) | `extern "C" atomic_safe float64 vo_text_try_parse_float64(c_in string v_receiver, c_inout uint8 v_present);` | [text/floating.h](../../../stdlib/text/native/floating.h#L158) |
| [parse_integer.vo4:3](../../../stdlib/text/src/text/parse_integer.vo4#L3) | `extern "C" atomic_safe int64 vo_text_try_parse_int64(c_in string v_receiver, c_inout uint8 v_present);` | [text/integer.h](../../../stdlib/text/native/integer.h#L30) |
| [parse_integer.vo4:96](../../../stdlib/text/src/text/parse_integer.vo4#L96) | `extern "C" atomic_safe uint64 vo_text_try_parse_uint64(c_in string v_receiver, c_inout uint8 v_present);` | [text/integer.h](../../../stdlib/text/native/integer.h#L25) |
| [parse_scalar.vo4:3](../../../stdlib/text/src/text/parse_scalar.vo4#L3) | `extern "C" atomic_safe uint8 vo_text_try_parse_bool(c_in string v_receiver, c_inout uint8 v_present);` | [text/utilities.h](../../../stdlib/text/native/utilities.h#L20) |
| [parse_scalar.vo4:18](../../../stdlib/text/src/text/parse_scalar.vo4#L18) | `extern "C" atomic_safe char4 vo_text_try_parse_char4(c_in string v_receiver, c_inout uint8 v_present);` | [text/utilities.h](../../../stdlib/text/native/utilities.h#L28) |
| [search.vo4:3](../../../stdlib/text/src/text/search.vo4#L3) | `extern "C" atomic_safe bool vo_text_contains(c_in string v_receiver, c_in string v_pattern);` | [text/operations.h](../../../stdlib/text/native/operations.h#L20) |
| [search.vo4:9](../../../stdlib/text/src/text/search.vo4#L9) | `extern "C" atomic_safe bool vo_text_contains_any(c_in string v_receiver, c_in string v_chars);` | [text/operations.h](../../../stdlib/text/native/operations.h#L78) |
| [search.vo4:15](../../../stdlib/text/src/text/search.vo4#L15) | `extern "C" atomic_safe bool vo_text_contains_rune(c_in string v_receiver, int64 v_rune);` | [text/operations.h](../../../stdlib/text/native/operations.h#L64) |
| [search.vo4:21](../../../stdlib/text/src/text/search.vo4#L21) | `extern "C" atomic_safe int64 vo_text_count(c_in string v_receiver, c_in string v_part);` | [text/operations.h](../../../stdlib/text/native/operations.h#L113) |
| [search.vo4:27](../../../stdlib/text/src/text/search.vo4#L27) | `extern "C" atomic_safe int64 vo_text_code_point_count(c_in string v_receiver);` | [text/operations.h](../../../stdlib/text/native/operations.h#L40) |
| [search.vo4:33](../../../stdlib/text/src/text/search.vo4#L33) | `extern "C" atomic_safe int64 vo_text_index_of(c_in string v_receiver, c_in string v_part);` | [text/operations.h](../../../stdlib/text/native/operations.h#L90) |
| [search.vo4:39](../../../stdlib/text/src/text/search.vo4#L39) | `extern "C" atomic_safe int64 vo_text_last_index_of(c_in string v_receiver, c_in string v_part);` | [text/operations.h](../../../stdlib/text/native/operations.h#L98) |
| [search.vo4:45](../../../stdlib/text/src/text/search.vo4#L45) | `extern "C" atomic_safe bool vo_text_starts_with(c_in string v_receiver, c_in string v_prefix);` | [text/operations.h](../../../stdlib/text/native/operations.h#L26) |
| [search.vo4:51](../../../stdlib/text/src/text/search.vo4#L51) | `extern "C" atomic_safe bool vo_text_ends_with(c_in string v_receiver, c_in string v_suffix);` | [text/operations.h](../../../stdlib/text/native/operations.h#L33) |
| [search.vo4:57](../../../stdlib/text/src/text/search.vo4#L57) | `extern "C" atomic_safe int64 vo_text_compare(c_in string v_receiver, c_in string v_other);` | [text/operations.h](../../../stdlib/text/native/operations.h#L135) |
| [template.vo4:4](../../../stdlib/text/src/text/template.vo4#L4) | `extern "C" atomic_safe c_out string vo_text_template_start();` | [text/template.h](../../../stdlib/text/native/template.h#L8) |
| [template.vo4:7](../../../stdlib/text/src/text/template.vo4#L7) | `extern "C" atomic_safe c_out string vo_text_template_literal(c_in string v_part);` | [text/template.h](../../../stdlib/text/native/template.h#L14) |
| [template.vo4:10](../../../stdlib/text/src/text/template.vo4#L10) | `extern "C" atomic_safe c_out string vo_text_template_text(c_in string v_part);` | [text/template.h](../../../stdlib/text/native/template.h#L20) |
| [template.vo4:13](../../../stdlib/text/src/text/template.vo4#L13) | `extern "C" atomic_safe c_out string vo_text_template_null();` | [text/template.h](../../../stdlib/text/native/template.h#L26) |
| [template.vo4:16](../../../stdlib/text/src/text/template.vo4#L16) | `extern "C" atomic_safe c_out string vo_text_template_finish();` | [text/template.h](../../../stdlib/text/native/template.h#L32) |
| [transform.vo4:3](../../../stdlib/text/src/text/transform.vo4#L3) | `extern "C" atomic_safe c_out string vo_text_repeat(c_in string v_receiver, int64 v_count);` | [text/operations.h](../../../stdlib/text/native/operations.h#L271) |
| [transform.vo4:9](../../../stdlib/text/src/text/transform.vo4#L9) | `extern "C" atomic_safe c_out string vo_text_replace_matches(c_in string v_receiver, c_in string v_pattern, c_in string v_replacement, int64 v_limit);` | [text/operations.h](../../../stdlib/text/native/operations.h#L238) |
| [transform.vo4:15](../../../stdlib/text/src/text/transform.vo4#L15) | `extern "C" atomic_safe c_out string vo_text_replace_all(c_in string v_receiver, c_in string v_pattern, c_in string v_replacement);` | [text/operations.h](../../../stdlib/text/native/operations.h#L265) |
| [transform.vo4:21](../../../stdlib/text/src/text/transform.vo4#L21) | `extern "C" atomic_safe c_out string vo_text_slice(c_in string v_receiver, int64 v_start, int64 v_end);` | [text/operations.h](../../../stdlib/text/native/operations.h#L163) |
| [trim.vo4:3](../../../stdlib/text/src/text/trim.vo4#L3) | `extern "C" atomic_safe c_out string vo_text_trim_into(c_in string v_receiver);` | [text/operations.h](../../../stdlib/text/native/operations.h#L208) |
| [trim.vo4:9](../../../stdlib/text/src/text/trim.vo4#L9) | `extern "C" atomic_safe c_out string vo_text_trim_space(c_in string v_receiver);` | [text/operations.h](../../../stdlib/text/native/operations.h#L214) |
| [trim.vo4:15](../../../stdlib/text/src/text/trim.vo4#L15) | `extern "C" atomic_safe c_out string vo_text_trim_chars(c_in string v_receiver, c_in string v_chars);` | [text/operations.h](../../../stdlib/text/native/operations.h#L220) |
| [trim.vo4:21](../../../stdlib/text/src/text/trim.vo4#L21) | `extern "C" atomic_safe c_out string vo_text_trim_left(c_in string v_receiver, c_in string v_chars);` | [text/operations.h](../../../stdlib/text/native/operations.h#L226) |
| [trim.vo4:27](../../../stdlib/text/src/text/trim.vo4#L27) | `extern "C" atomic_safe c_out string vo_text_trim_right(c_in string v_receiver, c_in string v_chars);` | [text/operations.h](../../../stdlib/text/native/operations.h#L232) |
| [trim.vo4:33](../../../stdlib/text/src/text/trim.vo4#L33) | `extern "C" atomic_safe c_out string vo_text_trim_prefix(c_in string v_receiver, c_in string v_prefix);` | [text/operations.h](../../../stdlib/text/native/operations.h#L173) |
| [trim.vo4:39](../../../stdlib/text/src/text/trim.vo4#L39) | `extern "C" atomic_safe c_out string vo_text_trim_suffix(c_in string v_receiver, c_in string v_suffix);` | [text/operations.h](../../../stdlib/text/native/operations.h#L180) |

## textcase

No public entries or Vo4 externs. Twelve private C entry points are declared by text. See the Unicode selection table in the audit.

[Current manifest and native selection](../../../stdlib/text/vo4.toml)
