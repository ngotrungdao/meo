#ifndef MEO_LEXER_VOCABULARY_H
#define MEO_LEXER_VOCABULARY_H

/*
 * Fixed Meo token spellings consumed by the editor grammar generator.
 * The lexer still emits NAME for words; the parser decides their context.
 */

#define MEO_VOCABULARY_CONTROL(X) \
    X("break") X("case") X("catch") X("continue") X("default") X("do") \
    X("else") X("finally") X("for") X("if") X("return") X("rethrow") \
    X("switch") X("throw") X("try") X("while")

#define MEO_VOCABULARY_DECLARATION(X) \
    X("abstract") X("alias") X("async") X("await") X("builtin") \
    X("class") X("constructor") X("copy") X("embed") X("enum") \
    X("exception") X("export") X("extends") X("extern") X("flags") \
    X("implements") X("import") X("interface") X("isolate") X("module") \
    X("new") X("override") X("record") X("static") X("struct") X("transfer") \
    X("unsafe") X("virtual") X("weak")

#define MEO_VOCABULARY_MODIFIER(X) \
    X("atomic") X("atomic_safe") X("const") X("protected") X("public") \
    X("own") X("required")

#define MEO_VOCABULARY_LITERALS(X) \
    X("false") X("none") X("null") X("true")

#define MEO_VOCABULARY_OPERATOR_WORDS(X) \
    X("as") X("in") X("is")

#define MEO_VOCABULARY_TYPES(X) \
    X("bool") X("Channel") X("char4") X("cstring") X("float32") \
    X("float64") X("int8") X("int16") X("int32") X("int64") \
    X("Isolate") X("List") X("Map") X("nativebuffer") X("nativeresource") \
    X("Receiver") X("ReceiveResult") X("Sender") X("Set") X("string") X("Task") \
    X("uint8") X("uint16") X("uint32") X("uint64") X("void")

#define MEO_VOCABULARY_OPERATORS(X) \
    X("??=") X("??") X("?.") X("=>") X("==") X("!=") X("<=") X(">=") \
    X("||") X("&&") X("+") X("-") X("*") X("/") X("%") X("<") X(">") \
    X("|") X("&") X("^") X("=") X("!") X("~") X("?")

#define MEO_VOCABULARY_PUNCTUATION(X) \
    X("{") X("}") X("[") X("]") X("(") X(")") X(",") X(";") X(".") X(":")

#endif
