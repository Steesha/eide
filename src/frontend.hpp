#pragma once
#include "compiler.hpp"
#include "syntax.hpp"
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/Module.h>
#include <QVector>

namespace e::ir {
using namespace llvm;
enum T { Void, Byte, Short, Int, Long, Float, Real, Bool, Date, Text, Binary, Array };
inline bool managed(T t) {return t==Text || t==Binary || t==Array;}
inline bool fp(T t) {return t==Float || t==Real || t==Date;}
inline bool numeric(T t) {return t>=Byte && t<=Real;}
inline Str key(const Str &s) {return s.toCaseFolded();}
T resolve(const Str &name,bool result=false);
Str typeName(T t);

struct V {
    T t=Void;
    Value *v=nullptr;
    T elem=Void;
};
struct Slot {
    T t=Void;
    Value *addr=nullptr;
    T elem=Void;
    QVector<int> dims;
    Slot()=default;
    Slot(T t,Value *addr,T elem=Void): t(t),addr(addr),elem(elem){}
};
struct Parameter {
    Str name;
    T t, elem;
    bool ref,optional;
};
struct Proc {
    const Method *method=nullptr;
    Function *fn=nullptr;
    Str unit;
    T ret=Void;
    QVector<Parameter> params;
};
struct Control {
    Str path,kind,unit;
};
struct Flow {
    Str tag,location;
    BasicBlock *next=nullptr,*end=nullptr,*body=nullptr,*step=nullptr;
    Slot counter;
    Value *delta=nullptr;
    bool alternative=false;
    explicit Flow(const Line &l):tag(l.directive),location(l.location()) {}
};
struct Generator {
    LLVMContext ctx;
    llvm::Module module{"易程序",ctx};
    IRBuilder<> b{ctx};
    const Project &project;
    Source source;
    QMap<Str,Proc> methods;
    QMap<Str,Slot> globals,locals;
    QMap<Str,Expr> constants;
    QSet<Str> expanding;
    QMap<Str,Control> controls;
    QMap<Str,Str> windows;
    List forms;
    Proc *proc=nullptr;
    Function *fn=nullptr;
    QVector<Value*> temps,owned;
    QVector<Flow> flow;
    int exprDepth=0;

    explicit Generator(const Project &p):project(p),source(Source::parse(p)){}
    Type *type(T t);
    Constant *zero(T t);
    Value *str(const Str &s);
    Value *runtime(const char *name,Type *ret,ArrayRef<Value*> args={});
    V managedCall(const char *name,ArrayRef<Value*> args,T t=Text,T elem=Void);
    void cleanup();
    void cleanupLocals();
    Value *alloc(Type *t,const Str &name);
    Value *indices(const QVector<Value*> &values);
    Slot slot(const Line &l,bool global,const Str &scope);
    Slot variable(const Str &name);
    Slot address(const Expr &x);
    V load(const Slot &a);
    void assign(const Slot &a,V x);
    void store(const Expr &dest,V x);
    void initArray(const Slot &a);
    void declarations();
    void body(Proc &f);
    void mainFunction();
    void generate();
    V convert(V x,T t);
    V toText(V x);
    V literal(const Bytes &data,T t=Text);
    V integer(int n) {return {Int,b.getInt32(n)};}
    V boolean(bool n) {return {Bool,b.getInt1(n)};}
    V expr(const Expr &x);
    V binary(const Str &op,V a,V c);
    V operation(const Str &op,const QVector<Expr> &args);
    V builtin(const Expr &call);
    V invoke(Proc &target,const QVector<Expr> &args);
    Proc *function(const Str &name);
    Control control(const Expr &x);
    V get(const Expr &x);
    V command(const Expr &call);
    void initForms();
    void bind();
    void line(const Line &l);
    void controlFlow(const Line &l);
    void finish(V result);
    BasicBlock *block(const char *name) {return BasicBlock::Create(ctx,name,fn);}
    void go(BasicBlock *target) {b.CreateBr(target);}
    void at(BasicBlock *target) {b.SetInsertPoint(target);}
};
} // namespace e::ir
