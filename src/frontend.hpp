#pragma once
#include "compiler.hpp"
#include "ir_types.hpp"
#include "syntax.hpp"
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/Module.h>
#include <QVector>

namespace e::ir {
using namespace llvm;
inline Str key(const Str &s) {
    return s.toCaseFolded();
}

struct V {
    T t = Void;
    Value *v = nullptr;
    T elem = Void;
    Str widget;
    Value *fontOwner = nullptr, *fontKey = nullptr;
    // A direct load can supply an optional output (binary cursor, DLL buffer)
    // without evaluating a member receiver or array subscript twice.
    Value *sourceSlot = nullptr;
    bool classTemporary = false;
    V() = default;
    V(T t, Value *v, T elem = Void, Str kind = {}) : t(t), v(v), elem(elem), widget(std::move(kind)) {}
};
struct Slot {
    T t = Void;
    Value *addr = nullptr;
    T elem = Void;
    QVector<int> dims;
    Value *present = nullptr;
    bool refField = false;
    Str widget;
    Slot() = default;
    Slot(T t, Value *addr, T elem = Void) : t(t), addr(addr), elem(elem) {}
};
struct Parameter {
    Str name;
    T t, elem;
    bool ref, optional;
    bool indirect = false; // Explicit references, arrays and user-defined types.
    bool flexible = false; // Public SDK argument accepts one value or an array.
    bool flatten = false;  // Collect repeated values and arrays in argument order.
    bool integerCallback = false, selector = false, threadEntry = false, textOrBinary = false;
    bool voidCallback = false; // Statically checked, parameter-only 无参回调.
    QVector<T> acceptedObjects{};
    Str widget{};
};
struct Proc {
    const Method *method = nullptr;
    Function *fn = nullptr;
    Str unit;
    T ret = Void, returnElement = Void;
    T owner = Void;
    int dispatch = -1;
    bool libraryCommand = false;
    QVector<Parameter> params;
    QVector<Value *> instanceUses; // Global slots, class factories and calls in source order.
};
struct Foreign {
    Line head;
    QVector<Line> parameters;
};
struct NativeCommand {
    Str symbol, lib, name;
    Library::Signature::Abi abi;
    QMap<Id, T> types;
    enum Binding { Runtime, Source, Intrinsic };
    Binding binding = Runtime;
    int ordinal = -1;
};
struct NativeType {
    Str name;
    Function *create = nullptr;
    QMap<Str, NativeCommand> methods;
    QMap<Str, Str> unavailable;
    QStringList events;
    QMap<Str, Library::Signature> eventSignatures;
    bool component = false;
    QMap<Str, Str> properties;
    QSet<Str> writable;
};
struct Aggregate {
    Str name;
    Line head;
    bool isClass = false;
    T base = Void;
    QVector<Line> members;
    QVector<Slot> fields;
    QMap<Str, int> index; // Only fields declared by this class can be named here.
    QStringList fieldNames;
    QVector<Proc *> vtable;
    Constant *table = nullptr;
    Function *create = nullptr, *destroy = nullptr;
};
struct Control {
    Str path, kind, unit;
    Slot component{};
    Json settings;
};
struct Flow {
    Str tag, location;
    BasicBlock *next = nullptr, *end = nullptr, *body = nullptr, *step = nullptr;
    Slot counter;
    Value *delta = nullptr;
    bool alternative = false;
    explicit Flow(const Line &l) : tag(l.directive), location(l.location()) {}
};
struct Generator {
    LLVMContext ctx;
    llvm::Module module{"易程序", ctx};
    IRBuilder<> b{ctx};
    const Project &project;
    Source source;
    QMap<Str, Proc> methods;
    QHash<Str, Str> globalMethods; // Short name -> qualified name, empty if ambiguous.
    QMap<Str, Foreign> imports;
    QMap<Str, NativeCommand> nativeCommands;
    QStringList sourceLibraries;
    QMap<Str, Str> linkedPorts;
    QMap<T, NativeType> nativeTypes;
    // SDK library 1 is always krnln. Other IDs belong to this linked program.
    Id nextLibraryId = 2;
    QMap<T, Id> runtimeTypes;
    QMap<Str, Id> runtimeWidgets;
    QMap<Str, QJsonValue> libraryConstants, exactConstants;
    void importEnums(const Library &lib);
    QMap<Str, Str> unported;
    QMap<Str, T> userTypes;
    QMap<T, Aggregate> aggregates;
    QSet<Str> widgetTypes;
    QMap<Str, Library> widgetLibraries;
    QMap<Str, Slot> globals, locals;
    QVector<Slot> managedGlobals;
    QMap<Str, Expr> constants;
    QSet<Str> expanding;
    QMap<Str, Control> controls;
    QMap<Str, Str> windows;
    List forms;
    Proc *proc = nullptr;
    Value *self = nullptr, *searchCursor = nullptr;
    Function *fn = nullptr;
    QVector<Value *> temps, owned;
    QHash<Value *, Slot> localInstances;
    QVector<Function *> eventHandlers;
    QVector<QPair<BasicBlock *, Value *>> instanceUses;
    QVector<Instruction *> exits;
    QVector<Flow> flow;
    int exprDepth = 0;
    bool debug = false, threads = false;
    BasicBlock *threadExit = nullptr;
    const Line *statement = nullptr;
    void debugInit();
    void debugVariables();
    void trace(const Line &line);

    const MacroTarget buildTarget;
    Generator(const Project &p, const MacroTarget &target)
        : project(p), source(Source::parse(p)), buildTarget(target) {}
    T resolve(const Str &name, bool result = false) const;
    Str typeName(T t) const;
    V dataType(V value);
    Str programName(int kind) const;
    Type *type(T t);
    Constant *zero(T t);
    Value *str(const Str &s);
    Value *runtime(const char *name, Type *ret, ArrayRef<Value *> args = {});
    V managedCall(const char *name, ArrayRef<Value *> args, T t = Text, T elem = Void);
    void cleanup();
    void releaseSlot(Value *address);
    void cleanupLocals();
    Value *alloc(Type *t, const Str &name);
    Value *indices(const QVector<Value *> &values);
    Slot shape(const Line &l);
    Slot slot(const Line &l, bool global, const Str &scope);
    Slot lookup(const Str &name);
    Slot variable(const Str &name);
    Function *instanceFactory(const Slot &slot) const;
    Slot used(Slot slot);
    void initializeInstances(Instruction *entry);
    QVector<Slot> globalInstances();
    Slot windowField(const Expr &x);
    Slot address(const Expr &x);
    static bool referenceable(const Expr &x) {
        return x.kind == Expr::Name || x.kind == Expr::Member || x.kind == Expr::Index;
    }
    Slot temporaryArgument(V value, SmallVectorImpl<Value *> &releases);
    V load(const Slot &a);
    void assign(const Slot &a, V x);
    void store(const Expr &dest, V x);
    void initArray(const Slot &a);
    void initialize(const Slot &a);
    void declareTypes();
    void defineTypes();
    void layout(T t, QSet<T> &active);
    void constructor(T t);
    bool derives(T t, T parent) const;
    Proc *member(T t, const Str &name);
    void checkBaseField(T t, const Str &name) const;
    Slot field(V object, const Str &name);
    V copyValue(V x);
    void declarations();
    void declareImports();
    Function *win32Callbacks = nullptr;
    QHash<Function *, Function *> win32Aliases;
    Function *workerLookup = nullptr;
    Value *localWorker(Value *pointer);
    void defineWorkerLookup();
    Function *procedureLookups[3] = {};
    Value *localProcedure(Value *bits, unsigned eventArguments = 0);
    bool acceptsEvent(const Proc &method, unsigned arguments) const;
    void defineProcedureLookup();
    Value *dllAddress(Value *pointer);
    void defineWin32Callbacks();
    V invokeExternal(const Foreign &target, const QVector<Expr> &args);
    void addLibrary(const Library &lib);
    V special(const Str &name, const QVector<Expr> &args);
    Value *checkedThreadEntry(const Expr &arg, bool hasValue);
    Value *checkedCallback(const Expr &arg, bool withInteger);
    V invokeSource(const NativeCommand &cmd, const QVector<Expr> &args, Value *object);
    void supportLifetime();
    Value *recordScan(const NativeCommand &cmd, const QVector<Expr> &args, Value *alias);
    V invokeNative(const NativeCommand &command, const QVector<Expr> &args, Value *object = nullptr);
    void body(Proc &f);
    bool checkBody(Proc &f, QStringList *errors);
    void mainFunction();
    void linkedBodies(QStringList *errors);
    void generate(Output kind);
    V convert(V x, T t);
    V toText(V x);
    V literal(const Bytes &data, T t = Text);
    V integer(int n) { return {Int, b.getInt32(n)}; }
    V boolean(bool n) { return {Bool, b.getInt1(n)}; }
    V expr(const Expr &x, bool expectBinary = false);
    V binary(const Str &op, V a, V c);
    V operation(const Str &op, const QVector<Expr> &args);
    V builtin(const Expr &call, bool expectBinary);
    V toBinary(V value);
    V binaryLiteral(const Expr &value);
    V arrayLiteral(const Expr &value, T elem = Void);
    bool fillIntegerTable(const Expr &value, V array);
    V collectValues(const Expr &list, T element, const Str &name);
    V readBinary(const QVector<Expr> &args);
    V unpackScalar(Value *data, T result, Value *pos, Value *index);
    V invoke(Proc &target, const QVector<Expr> &args, Value *object = nullptr);
    Proc *function(const Str &name);
    Control control(const Expr &x);
    bool isControl(const Expr &x);
    V controlValue(const Expr &x);
    V nativeProperty(V object, const Str &name, const V *input = nullptr);
    V get(const Expr &x);
    V command(const Expr &call);
    V itemCommand(V object, const Expr &call);
    Str widgetProperty(const Str &kind, const Str &name) const;
    bool binaryProperty(const Str &kind, const Str &name) const;
    void initForms();
    void bind();
    void line(const Line &l);
    void controlFlow(const Line &l);
    bool canReturnByteAddress(const Proc &target) const;
    void keepReturnedBytes(Value *result);
    void finish(V result);
    BasicBlock *block(const char *name) { return BasicBlock::Create(ctx, name, fn); }
    void go(BasicBlock *target) { b.CreateBr(target); }
    void at(BasicBlock *target) { b.SetInsertPoint(target); }
};
} // namespace e::ir
