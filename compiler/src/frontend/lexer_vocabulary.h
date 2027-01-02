#ifndef MEO_LEXER_VOCABULARY_H
#define MEO_LEXER_VOCABULARY_H

/*
 * Fixed Meo token spellings consumed by the editor grammar generator.
 * The lexer still emits NAME for words; the parser decides their context.
 */

#define MEO_VOCABULARY_CONTROL(X) \
    X("break") X("case") X("catch") X("continue") X("default") \
    X("else") X("finally") X("for") X("if") X("return") X("rethrow") \
    X("switch") X("throw") X("try") X("while")

#define MEO_VOCABULARY_DECLARATION(X) \
    X("this") X("super") X("interface") X("Function") X("abstract") X("alias") X("async") X("await") X("builtin") \
    X("class") X("constructor") X("copy") X("embed") X("enum") \
    X("exception") X("export") X("extends") X("extern") X("flags") \
    X("implements") X("import") X("interface") X("isolate") X("module") \
    X("new") X("override") X("record") X("static") X("struct") X("transfer") \
    X("unsafe") X("virtual") X("weak")

#define MEO_VOCABULARY_MODIFIER(X) \
    X("atomic") X("atomic_safe") X("const") X("protected") X("public") \
    X("final") X("noncopyable") X("indexed") X("iterates") X("iterable") \
    X("own") X("required") \
    X("c_callback_int64") X("c_callback_done") X("c_int") \
    X("c_size_t") X("c_long") X("c_unsigned_long") \
    X("c_ptrdiff_t") X("c_intptr_t") X("c_uintptr_t") \
    X("c_char") X("c_signed_char") X("c_unsigned_char") \
    X("c_short") X("c_unsigned_short") X("c_unsigned_int") \
    X("c_long_long") X("c_unsigned_long_long") X("c_intmax_t") \
    X("c_uintmax_t") X("c_take_if_true") X("c_take_if_false") \
    X("c_take_always") X("c_take_if_null") X("c_take_if_nonnull") \
    X("c_take_if_zero") X("c_take_if_nonzero") X("c_take_if_eq") \
    X("c_take_if_ne") X("c_release_if_nonzero") X("c_owned_out_if_true") \
    X("c_owned_out_if_false") X("c_owned_out_if_zero") X("c_owned_out_if_nonzero") \
    X("c_owned_out_if_null") X("c_owned_out_if_nonnull") X("c_owned_out_if_eq") \
    X("c_owned_out_if_ne") X("c_array") X("c_array_inout") \
    X("c_array_out") X("c_in") X("c_inout") \
    X("c_ptr") X("c_owned") X("c_borrow") \
    X("c_owned_out") X("c_reply_int64") X("limits") \
    X("dependsOn") X("borrow")

#define MEO_VOCABULARY_LITERALS(X) \
    X("false") X("null") X("true")

#define MEO_VOCABULARY_OPERATOR_WORDS(X) \
    X("as") X("in") X("is")

#define MEO_VOCABULARY_TYPES(X) \
    X("bool") X("c_reply") X("Channel") X("char4") X("cstring") X("float32") \
    X("float64") X("int8") X("int16") X("int32") X("int64") \
    X("Isolate") X("List") X("Map") X("nativebuffer") X("nativeresource") \
    X("Receiver") X("ReceiveResult") X("Sender") X("Set") X("string") X("Task") \
    X("uint8") X("uint16") X("uint32") X("uint64") X("void")

#define MEO_RADICES(X) X("xX", 16, "0-9a-fA-F") X("bB", 2, "01") X("oO", 8, "0-7")

#define MEO_VOCABULARY_SHIFTS(X) X("<<", 9) X(">>", 9)

#define MEO_VOCABULARY_COMPARISONS(X) \
    X("==", 7) X("!=", 7) X("<=", 8) X(">=", 8) X("<", 8) X(">", 8)

#define MEO_VOCABULARY_MASKS(X) X("|", 4) X("&", 6) X("^", 5) X("~", 0)

#define MEO_VOCABULARY_OPERATORS(X) \
    MEO_VOCABULARY_COMPARISONS(X) MEO_VOCABULARY_MASKS(X) \
    X("?""?=", 0) X("??", COALESCE_PRECEDENCE) X("?.", 0) X("=>", 0) \
    X("||", 2) X("&&", 3) X("+", 10) X("-", 10) X("*", 11) X("/", 11) X("%", 11) \
    X("=", 0) X("!", 0) X("?", 0)

#define MEO_VOCABULARY_PUNCTUATION(X) \
    X("{", 0) X("}", 0) X("[", 0) X("]", 0) X("(", 0) X(")", 0) X(",", 0) X(";", 0) X(".", 0) X(":", 0)

#endif
