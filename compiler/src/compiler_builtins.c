#include "compiler_core_internal.h"

static void install_filesystem_function(Module *module, const char *path, int operation) {
    int writing = operation == BUILTIN_FILE_WRITE;
    int creating = operation == BUILTIN_FILE_CREATE;
    int truncating = operation == BUILTIN_FILE_TRUNCATE;
    int information = operation == BUILTIN_FILE_INFO;
    int create_directory = operation == BUILTIN_DIRECTORY_CREATE;
    int list_directory = operation == BUILTIN_DIRECTORY_LIST;
    int remove_file = operation == BUILTIN_FILE_REMOVE;
    int remove_directory = operation == BUILTIN_DIRECTORY_REMOVE;
    int rename_path = operation == BUILTIN_PATH_RENAME;
    int read_text_all = operation == BUILTIN_FILE_READ_TEXT_ALL || operation == BUILTIN_FILE_READ_TEXT_ASYNC_ALL;
    int async_read = operation == BUILTIN_FILE_READ_TEXT_ASYNC || operation == BUILTIN_FILE_READ_TEXT_ASYNC_ALL;
    int read_text = operation == BUILTIN_FILE_READ_TEXT || read_text_all || async_read;
    int write_text = operation == BUILTIN_FILE_WRITE_TEXT;
    int save_text = operation == BUILTIN_FILE_SAVE_TEXT;
    Function *function = allocate(sizeof(*function));
    function->name = (Token){NAME, writing ? "writeAt" : creating ? "createFile" :
                                   truncating ? "truncateFile" : information ? "info" :
                                   create_directory ? "createDirectory" :
                                   remove_file ? "removeFile" :
                                   remove_directory ? "removeDirectory" :
                                   rename_path ? "rename" :
                                   list_directory ? "listDirectory" :
                                   async_read ? "readTextAsync" : read_text ? "readText" : write_text ? "writeText" :
                                   save_text ? "saveText" : "readAt", 1, path, NULL, module};
    Token info_name = {NAME, "FileInfo", 1, path, NULL, module};
    StructType *info = find_struct(info_name);
    if (!info || !info->defined)
        fail("missing built-in FileInfo type");
    function->type = read_text ? TEXT : information ? info->type :
                     creating || truncating || create_directory || list_directory ||
                     remove_file || remove_directory || rename_path || write_text || save_text ? VOID : INTEGER;
    function->exported = 1;
    function->builtin_file = operation;
    Binding **tail = &function->parameters;
    const Type types[] = {TEXT, rename_path || write_text || save_text ? TEXT : truncating || read_text ? INTEGER : list_directory ? OBJECT : NATIVE_BUFFER_ARG, INTEGER, INTEGER};
    const char *names[] = {rename_path ? "v_source" : "v_path",
                           rename_path ? "v_destination" : write_text || save_text ? "v_text" : truncating ? "v_length" : read_text ? "v_maxBytes" : list_directory ? "s_names" : "v_buffer",
                           list_directory ? "v_maxEntries" : writing ? "v_length" : "v_offset",
                           list_directory ? "v_maxBytes" : "v_offset"};
    for (unsigned i = 0; i < (unsigned)(creating || information || create_directory || remove_file || remove_directory || read_text_all ? 1 :
                                        truncating || rename_path || read_text || write_text || save_text ? 2 : writing || list_directory ? 4 : 3); ++i) {
        *tail = allocate(sizeof(**tail));
        (*tail)->name = names[i];
        (*tail)->type = types[i];
        if (list_directory && i == 1)
            (*tail)->list_type = value_list_type(TEXT);
        tail = &(*tail)->next;
    }
    function->next = functions;
    functions = function;
}

void compiler_install_filesystem(Module *module, const void *package) {
    static const Vo4Source source = {
        "<builtin.filesystem>",
        "module filesystem; public exception FileError {"
        " string v_operation; int64 v_code; bool v_closeFailed; int64 v_closeCode; }"
        " public enum PathKind { Missing, File, Directory, Other }"
        " public struct FileInfo { bool v_exists; PathKind v_kind; int64 v_size; }"
    };
    compiler_parse_source(source, module, 0, package);
    install_filesystem_function(module, source.path, BUILTIN_FILE_READ);
    install_filesystem_function(module, source.path, BUILTIN_FILE_READ_TEXT);
    install_filesystem_function(module, source.path, BUILTIN_FILE_READ_TEXT_ALL);
    install_filesystem_function(module, source.path, BUILTIN_FILE_READ_TEXT_ASYNC);
    install_filesystem_function(module, source.path, BUILTIN_FILE_READ_TEXT_ASYNC_ALL);
    install_filesystem_function(module, source.path, BUILTIN_FILE_WRITE_TEXT);
    install_filesystem_function(module, source.path, BUILTIN_FILE_SAVE_TEXT);
    install_filesystem_function(module, source.path, BUILTIN_FILE_WRITE);
    install_filesystem_function(module, source.path, BUILTIN_FILE_CREATE);
    install_filesystem_function(module, source.path, BUILTIN_FILE_TRUNCATE);
    install_filesystem_function(module, source.path, BUILTIN_FILE_INFO);
    install_filesystem_function(module, source.path, BUILTIN_DIRECTORY_CREATE);
    install_filesystem_function(module, source.path, BUILTIN_DIRECTORY_LIST);
    install_filesystem_function(module, source.path, BUILTIN_FILE_REMOVE);
    install_filesystem_function(module, source.path, BUILTIN_DIRECTORY_REMOVE);
    install_filesystem_function(module, source.path, BUILTIN_PATH_RENAME);
}

void compiler_install_native(Module *module, const void *package) {
    static const Vo4Source source = {
        "<builtin.native>",
        "module native; public exception NativeStringError {"
        " string v_reason; int64 v_offset; }"
    };
    compiler_parse_source(source, module, 0, package);
}

void compiler_install_console(Module *module, const void *package) {
    static const Vo4Source source = {
        "<builtin.console>",
        "module console; public exception ConsoleError {"
        " string v_operation; int64 v_code; int64 v_offset; }"
    };
    compiler_parse_source(source, module, 0, package);
    for (int operation = BUILTIN_CONSOLE_READ_LINE; operation <= BUILTIN_CONSOLE_WRITE_ERROR; ++operation) {
        Function *function = allocate(sizeof(*function));
        int writing = operation != BUILTIN_CONSOLE_READ_LINE;
        function->name = (Token){NAME, operation == BUILTIN_CONSOLE_WRITE_ERROR ? "writeError" :
                                      writing ? "write" : "readLine", 1, source.path, NULL, module};
        function->type = writing ? VOID : NULL_TEXT;
        function->exported = 1;
        function->builtin_console = operation;
        if (writing) {
            function->parameters = allocate(sizeof(*function->parameters));
            function->parameters->name = "v_text";
            function->parameters->type = TEXT;
        }
        function->next = functions;
        functions = function;
    }
}

void compiler_install_net(Module *module, const void *package) {
    static const Vo4Source source = {
        "<builtin.net>",
        "module net; public exception NetworkError { string v_operation; int64 v_code; }"
    };
    compiler_parse_source(source, module, 0, package);
}

void compiler_install_process(Module *module, const void *package) {
    static const Vo4Source source = {
        "<builtin.process>",
        "module process; public exception ProcessError {"
        " string v_operation; int64 v_code; }"
        " public flags StreamReady { Stdout = 1, Stderr = 2, Stdin = 4, Exit = 8 }"
    };
    compiler_parse_source(source, module, 0, package);
    for (int operation = BUILTIN_PROCESS_ARGUMENT_COUNT; operation <= BUILTIN_PROCESS_SET_EXIT_CODE; ++operation) {
        Function *function = allocate(sizeof(*function));
        int indexed = operation == BUILTIN_PROCESS_ARGUMENT_AT;
        int setting = operation == BUILTIN_PROCESS_SET_EXIT_CODE;
        function->name = (Token){NAME, setting ? "setExitCode" : indexed ? "argumentAt" : "argumentCount", 1, source.path, NULL, module};
        function->type = setting ? VOID : indexed ? NULL_TEXT : INTEGER;
        function->exported = 1;
        function->builtin_process = operation;
        if (indexed || setting) {
            function->parameters = allocate(sizeof(*function->parameters));
            function->parameters->name = setting ? "v_code" : "v_index";
            function->parameters->type = INTEGER;
        }
        function->next = functions;
        functions = function;
    }
}
