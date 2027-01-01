#include "../ir_types.hpp"
#include "../rt_array.hpp"
#include "variant.hpp"
#include <algorithm>
#include <deque>
#include <iterator>
#include <limits>
#include <map>
#include <unordered_map>

using namespace e::rt;
namespace {
namespace type = e::ir;
thread_local QString lastError;
i32 failure(const char *message) {
    lastError = QString::fromUtf8(message);
    return 0;
}

// Containers own a snapshot. The Qt containers and values share storage
// until a node or one of its copies is edited.
enum Kind { Number, Boolean, DateTime, String, Binary };
struct Attribute {
    Kind kind;
    QVariant value;
};
struct Attributes {
    QHash<QString, Attribute> values;
    QStringList names;
};
struct Node : NativeObject {
    Attributes fields;
    Node *clone() const override { return new Node(*this); }
    i32 set(const QString &name, const ComponentValue *data, bool change) {
        if (fields.values.contains(name) != change)
            return failure(change ? "节点中不存在该名称的属性" : "节点中已经存在同名的属性");
        if (!data)
            return failure("属性值无效");
        const auto t = data->kind();
        Attribute attribute;
        if (type::numeric(t))
            attribute.kind = Number;
        else if (t == type::Bool)
            attribute.kind = Boolean;
        else if (t == type::Date)
            attribute.kind = DateTime;
        else if (t == type::Text)
            attribute.kind = String;
        else if (t == type::Binary)
            attribute.kind = Binary;
        else
            return failure("不支持该属性的数据类型");
        attribute.value = data->value;
        if (t == type::Date) {
            const auto dt = data->value.toDateTime();
            attribute.value = data->originalDate.value_or(serial(dt.date(), dt.time()));
        }
        if (!change)
            fields.names.append(name);
        fields.values.insert(name, attribute);
        return 1;
    }
    const Attribute *find(Object *name) const {
        auto it = fields.values.constFind(str(name));
        if (it != fields.values.cend())
            return &it.value();
        failure("节点中不存在该名称的属性");
        return nullptr;
    }
    i32 get(Object *name, Kind kind, void *out, i32 t) const {
        auto attr = find(name);
        if (!attr)
            return 0;
        if (kind != attr->kind)
            return failure("属性的数据类型不匹配");
        if (!out)
            return failure("输出变量无效");
        if (kind == DateTime)
            return storeValue(out, attr->value.toDouble());
        return writeValue(out, t, attr->value) ? 1 : failure("输出变量类型不匹配");
    }
};
i32 copyNode(Object **out, const Attributes &fields) {
    if (!out)
        return failure("输出节点无效");
    auto node = new Node;
    node->fields = fields;
    release(*out);
    *out = node;
    return 1;
}
constexpr i32 none = std::numeric_limits<i32>::min();
template <class Nodes> bool validKey(const Nodes &nodes, i32 &key, i32 supplied, i32 first) {
    if (!supplied) {
        if (nodes.empty())
            key = first;
        else {
            auto maximum = nodes.rbegin()->first;
            if (maximum == std::numeric_limits<i32>::max())
                return failure("键值超出范围");
            key = maximum + 1;
        }
    } else if (key < 0)
        return failure("键值不能为负数");
    return true;
}
struct List : NativeObject {
    std::map<i32, Attributes> nodes;
    i32 current = none;
    List *clone() const override { return new List(*this); }
    i32 first() const { return nodes.empty() ? none : nodes.begin()->first; }
    i32 last() const { return nodes.empty() ? none : nodes.rbegin()->first; }
    i32 remove(i32 key) {
        if (!nodes.erase(key))
            return failure("链表中不存在指定的节点");
        if (current == key)
            current = first();
        return 1;
    }
};
struct Sequence : NativeObject {
    std::deque<Attributes> nodes;
    Sequence *clone() const override { return new Sequence(*this); }
    i32 read(Object **out, bool stack, bool remove) {
        if (nodes.empty())
            return failure(stack ? "栈为空" : "队列为空");
        if (!copyNode(out, stack ? nodes.back() : nodes.front()))
            return 0;
        if (remove) {
            if (stack)
                nodes.pop_back();
            else
                nodes.pop_front();
        }
        return 1;
    }
};

// Child and parent links are keys, not owning pointers. Cloning preserves
// the exact shape and cursor, and deep trees never recurse on destruction.
struct BinaryTree : NativeObject {
    struct Branch {
        Attributes fields;
        i32 parent = none, left = none, right = none;
    };
    std::map<i32, Branch> nodes;
    i32 root = none, current = none;
    BinaryTree *clone() const override { return new BinaryTree(*this); }
    i32 insert(const Attributes &fields, i32 key, i32 supplied) {
        if (!validKey(nodes, key, supplied, -1))
            return 0;
        auto [it, inserted] = nodes.emplace(key, Branch{fields});
        if (!inserted)
            return failure("二叉树中已经存在相同键值的节点");
        if (root == none)
            root = current = key;
        else {
            // In an ordinary search tree a new leaf is the left child of
            // its successor or the right child of its predecessor. The
            // ordered index avoids walking a skewed tree on every insert.
            auto next = std::next(it);
            if (next != nodes.end() && next->second.left == none) {
                next->second.left = key;
                it->second.parent = next->first;
            } else {
                auto prev = std::prev(it);
                prev->second.right = key;
                it->second.parent = prev->first;
            }
        }
        return 1;
    }
    i32 move(i32 Branch::*link) {
        if (current == none || nodes.at(current).*link == none)
            return failure("二叉树中没有目标节点");
        current = nodes.at(current).*link;
        return 1;
    }
    i32 depth() const {
        if (root == none)
            return 0;
        std::vector<std::pair<i32, i32>> pending{{root, 1}};
        i32 result = 0;
        while (!pending.empty()) {
            auto [key, level] = pending.back();
            pending.pop_back();
            const auto &node = nodes.at(key);
            result = std::max(result, level);
            for (auto child : {node.left, node.right})
                if (child != none)
                    pending.emplace_back(child, level + 1);
        }
        return result;
    }
    void replaceLink(i32 old, i32 replacement) {
        i32 parent = nodes.at(old).parent;
        if (parent == none)
            root = replacement;
        else {
            auto &p = nodes.at(parent);
            (p.left == old ? p.left : p.right) = replacement;
        }
        if (replacement != none)
            nodes.at(replacement).parent = parent;
    }
    i32 remove(i32 key, bool subtree) {
        auto it = nodes.find(key);
        if (it == nodes.end())
            return failure("二叉树中不存在指定的节点");
        const auto &node = it->second;
        if (subtree) {
            replaceLink(key, none);
            std::vector<i32> pending{key};
            while (!pending.empty()) {
                auto item = nodes.find(pending.back());
                pending.pop_back();
                for (auto child : {item->second.left, item->second.right})
                    if (child != none)
                        pending.push_back(child);
                nodes.erase(item);
            }
        } else {
            if (node.left == none || node.right == none)
                replaceLink(key, node.left == none ? node.right : node.left);
            else {
                // The SDK promotes the greatest key on the left. Detach
                // its own left child first unless it is the direct child.
                auto prev = std::prev(it);
                if (prev->first != node.left) {
                    replaceLink(prev->first, prev->second.left);
                    prev->second.left = node.left;
                    nodes.at(node.left).parent = prev->first;
                }
                prev->second.right = node.right;
                nodes.at(node.right).parent = prev->first;
                replaceLink(key, prev->first);
            }
            nodes.erase(it);
        }
        current = root;
        return 1;
    }
};

struct Tree : NativeObject {
    using Id = quint64;
    struct Branch {
        Attributes fields;
        Id parent;
        size_t index;
        std::vector<Id> children;
    };
    std::unordered_map<Id, Branch> nodes;
    Id root = 0, current = 0, serial = 0;
    Tree *clone() const override { return new Tree(*this); }
    void clear() {
        nodes.clear();
        root = current = serial = 0;
    }
    void insert(const Attributes &fields) {
        auto id = ++serial;
        if (!root) {
            nodes.emplace(id, Branch{fields, 0, 0, {}});
            root = current = id;
        } else {
            auto &siblings = nodes.at(current).children;
            nodes.emplace(id, Branch{fields, current, siblings.size(), {}});
            siblings.push_back(id);
        }
    }
    i32 remove(bool subtree) {
        if (!current)
            return failure("树为空");
        auto &branch = nodes.at(current);
        if (!subtree && !branch.children.empty())
            return failure("当前节点有子节点");
        if (current == root) {
            clear();
            return 1;
        }
        auto &siblings = nodes.at(branch.parent).children;
        siblings.erase(siblings.begin() + branch.index);
        for (size_t i = branch.index; i < siblings.size(); ++i)
            nodes.at(siblings[i]).index = i;
        std::vector<Id> pending{current};
        while (!pending.empty()) {
            auto it = nodes.find(pending.back());
            pending.pop_back();
            const auto &children = it->second.children;
            pending.insert(pending.end(), children.begin(), children.end());
            nodes.erase(it);
        }
        current = root;
        return 1;
    }
};
struct Table : NativeObject {
    QMap<QByteArray, Attributes> items;
    Table *clone() const override { return new Table(*this); }
};
} // namespace

extern "C" {
Object *e_ds_last_error() {
    return text(lastError);
}
Object *e_ds_node_new() {
    return new Node;
}
void e_ds_node_reset(Node *n, const Node *source) {
    n->fields = source ? source->fields : Attributes{};
}
i32 e_ds_node_set(Node *n, Object *name, const ComponentValue *value, i32 change) {
    return n->set(str(name), value, change);
}
i32 e_ds_node_remove(Node *n, Object *name) {
    auto key = str(name);
    if (!n->fields.values.remove(key))
        return failure("节点中不存在该名称的属性");
    n->fields.names.removeOne(key);
    return 1;
}
i32 e_ds_node_names(Node *n, Array *out) {
    if (!out)
        return failure("属性名称数组无效");
    const auto &names = n->fields.names;
    i32 count = names.size();
    out->resize(false, 1, &count);
    for (i32 i = 0; i < count; ++i)
        out->data[i].object = text(names[i]);
    return 1;
}
i32 e_ds_node_kind(Node *n, Object *name, i32 *out) {
    auto attr = n->find(name);
    if (!attr)
        return 0;
    *out = attr->kind;
    return 1;
}
i32 e_ds_node_number(Node *n, Object *name, ComponentValue **out) {
    if (!out)
        return failure("输出变量无效");
    if (!*out) {
        const auto attr = n->find(name);
        if (!attr)
            return 0;
        if (attr->kind != Number)
            return failure("属性的数据类型不匹配");
        *out = new ComponentValue(attr->value);
        return 1;
    }
    // Convert only on success, using the destination's original width.
    const auto kind = (*out)->kind();
    if (!type::numeric(kind))
        return failure("属性值必须为数值型变量");
    i64 slot = 0;
    if (!n->get(name, Number, &slot, kind))
        return 0;
    auto result = new ComponentValue(typedValue(&slot, kind));
    release(*out);
    *out = result;
    return 1;
}
i32 e_ds_node_bool(Node *n, Object *name, quint8 *out) {
    return n->get(name, Boolean, out, type::Bool);
}
i32 e_ds_node_date(Node *n, Object *name, double *out) {
    return n->get(name, DateTime, out, type::Date);
}
i32 e_ds_node_text(Node *n, Object *name, Object **out) {
    return n->get(name, String, out, type::Text);
}
i32 e_ds_node_bytes(Node *n, Object *name, Object **out) {
    return n->get(name, Binary, out, type::Binary);
}

Object *e_ds_list_new() {
    return new List;
}
void e_ds_list_reset(List *l, const List *source) {
    if (!source) {
        l->nodes.clear();
        l->current = none;
        return;
    }
    l->nodes = source->nodes;
    l->current = source->current;
}
i32 e_ds_list_size(List *l) {
    return i32(l->nodes.size());
}
i32 e_ds_list_add(List *l, Node *n, i32 key, i32 supplied) {
    if (!validKey(l->nodes, key, supplied, 0))
        return 0;
    if (!l->nodes.emplace(key, n->fields).second)
        return failure("链表中已经存在相同键值的节点");
    if (l->current == none)
        l->current = key;
    return 1;
}
i32 e_ds_list_remove_head(List *l) {
    return l->remove(l->first());
}
i32 e_ds_list_remove_tail(List *l) {
    return l->remove(l->last());
}
i32 e_ds_list_remove_current(List *l) {
    return l->remove(l->current);
}
i32 e_ds_list_remove(List *l, i32 key) {
    return l->remove(key);
}
i32 e_ds_list_update(List *l, Node *n, i32 key) {
    auto it = l->nodes.find(key);
    if (it == l->nodes.end())
        return failure("链表中不存在指定的节点");
    it->second = n->fields;
    return 1;
}
i32 e_ds_list_update_current(List *l, Node *n) {
    return e_ds_list_update(l, n, l->current);
}
i32 e_ds_list_next(List *l) {
    auto it = l->nodes.upper_bound(l->current);
    if (it == l->nodes.end())
        return failure("没有下一个节点");
    l->current = it->first;
    return 1;
}
i32 e_ds_list_previous(List *l) {
    auto it = l->nodes.find(l->current);
    if (it == l->nodes.begin())
        return failure("没有上一个节点");
    l->current = std::prev(it)->first;
    return 1;
}
void e_ds_list_head(List *l) {
    l->current = l->first();
}
void e_ds_list_tail(List *l) {
    l->current = l->last();
}
i32 e_ds_list_find(List *l, i32 key) {
    if (!l->nodes.count(key))
        return failure("链表中不存在指定的节点");
    l->current = key;
    return 1;
}
i32 e_ds_list_key(List *l, i32 *out) {
    if (l->current == none)
        return failure("链表为空");
    *out = l->current;
    return 1;
}
i32 e_ds_list_get(List *l, Object **out, i32 key) {
    auto it = l->nodes.find(key);
    if (it == l->nodes.end())
        return failure("链表中不存在指定的节点");
    return copyNode(out, it->second);
}
i32 e_ds_list_current(List *l, Object **out) {
    return e_ds_list_get(l, out, l->current);
}

Object *e_ds_stack_new() {
    return new Sequence;
}
Object *e_ds_queue_new() {
    return new Sequence;
}
void e_ds_sequence_reset(Sequence *s, const Sequence *source) {
    if (source)
        s->nodes = source->nodes;
    else
        s->nodes.clear();
}
i32 e_ds_sequence_size(Sequence *s) {
    return i32(s->nodes.size());
}
i32 e_ds_sequence_read(Sequence *s, Object **out, i32 last, i32 remove) {
    return s->read(out, last, remove);
}
i32 e_ds_sequence_push(Sequence *s, Node *n) {
    s->nodes.push_back(n->fields);
    return 1;
}

Object *e_ds_bst_new() {
    return new BinaryTree;
}
void e_ds_bst_reset(BinaryTree *b, const BinaryTree *source) {
    if (!source) {
        b->nodes.clear();
        b->root = b->current = none;
        return;
    }
    b->nodes = source->nodes;
    b->root = source->root;
    b->current = source->current;
}
i32 e_ds_bst_size(BinaryTree *b) {
    return i32(b->nodes.size());
}
i32 e_ds_bst_depth(BinaryTree *b) {
    return b->depth();
}
i32 e_ds_bst_left(BinaryTree *b) {
    return b->move(&BinaryTree::Branch::left);
}
i32 e_ds_bst_right(BinaryTree *b) {
    return b->move(&BinaryTree::Branch::right);
}
i32 e_ds_bst_find(BinaryTree *b, i32 key) {
    if (!b->nodes.count(key))
        return failure("二叉树中不存在指定的节点");
    b->current = key;
    return 1;
}
i32 e_ds_bst_root(BinaryTree *b) {
    if (b->root == none)
        return failure("二叉树为空");
    b->current = b->root;
    return 1;
}
i32 e_ds_bst_parent(BinaryTree *b) {
    return b->move(&BinaryTree::Branch::parent);
}
i32 e_ds_bst_current(BinaryTree *b, Object **out) {
    if (b->current == none)
        return failure("二叉树为空");
    return copyNode(out, b->nodes.at(b->current).fields);
}
i32 e_ds_bst_key(BinaryTree *b, i32 *out) {
    if (b->current == none)
        return failure("二叉树为空");
    *out = b->current;
    return 1;
}
i32 e_ds_bst_insert(BinaryTree *b, Node *n, i32 key, i32 supplied) {
    return b->insert(n->fields, key, supplied);
}
i32 e_ds_bst_update(BinaryTree *b, Node *n, i32 key) {
    auto it = b->nodes.find(key);
    if (it == b->nodes.end())
        return failure("二叉树中不存在指定的节点");
    it->second.fields = n->fields;
    return 1;
}
i32 e_ds_bst_update_current(BinaryTree *b, Node *n) {
    return e_ds_bst_update(b, n, b->current);
}
i32 e_ds_bst_remove(BinaryTree *b, i32 key, i32 subtree) {
    return b->remove(key, subtree);
}
i32 e_ds_bst_remove_current(BinaryTree *b, i32 subtree) {
    return b->remove(b->current, subtree);
}

Object *e_ds_tree_new() {
    return new Tree;
}
void e_ds_tree_reset(Tree *t, const Tree *source) {
    if (!source) {
        t->clear();
        return;
    }
    t->nodes = source->nodes;
    t->root = source->root;
    t->current = source->current;
    t->serial = source->serial;
}
i32 e_ds_tree_size(Tree *t) {
    return i32(t->nodes.size());
}
i32 e_ds_tree_child(Tree *t) {
    if (!t->current)
        return failure("树为空");
    const auto &children = t->nodes.at(t->current).children;
    if (children.empty())
        return failure("没有子节点");
    t->current = children.front();
    return 1;
}
i32 e_ds_tree_sibling(Tree *t) {
    if (!t->current)
        return failure("树为空");
    const auto &n = t->nodes.at(t->current);
    if (!n.parent)
        return failure("根节点没有兄弟节点");
    const auto &siblings = t->nodes.at(n.parent).children;
    if (n.index + 1 >= siblings.size())
        return failure("没有下一个兄弟节点");
    t->current = siblings[n.index + 1];
    return 1;
}
i32 e_ds_tree_root(Tree *t) {
    if (!t->root)
        return failure("树为空");
    t->current = t->root;
    return 1;
}
i32 e_ds_tree_parent(Tree *t) {
    if (!t->current || t->current == t->root)
        return failure("没有父节点");
    t->current = t->nodes.at(t->current).parent;
    return 1;
}
i32 e_ds_tree_current(Tree *t, Object **out) {
    if (!t->current)
        return failure("树为空");
    return copyNode(out, t->nodes.at(t->current).fields);
}
i32 e_ds_tree_child_count(Tree *t) {
    return t->current ? i32(t->nodes.at(t->current).children.size()) : 0;
}
i32 e_ds_tree_insert(Tree *t, Node *n) {
    t->insert(n->fields);
    return 1;
}
i32 e_ds_tree_update(Tree *t, Node *n) {
    if (!t->current)
        return failure("树为空");
    t->nodes.at(t->current).fields = n->fields;
    return 1;
}
i32 e_ds_tree_remove(Tree *t, i32 subtree) {
    return t->remove(subtree);
}
i32 e_ds_tree_index(Tree *t) {
    return t->current ? i32(t->nodes.at(t->current).index + 1) : -1;
}

Object *e_ds_map_new() {
    return new Table;
}
i32 e_ds_map_put(Table *m, Object *key, Node *n) {
    m->items.insert(bytes(key), n->fields);
    return 1;
}
i32 e_ds_map_get(Table *m, Object *key, Object **out) {
    auto it = m->items.constFind(bytes(key));
    if (it == m->items.cend())
        return failure("表中不存在指定的键");
    return copyNode(out, it.value());
}
i32 e_ds_map_size(Table *m) {
    return m->items.size();
}
Object *e_ds_map_keys(Table *m) {
    auto out = new Array(true);
    i32 count = m->items.size();
    out->resize(false, 1, &count);
    size_t i = 0;
    for (auto it = m->items.cbegin(); it != m->items.cend(); ++it)
        out->data[i++].object = new Text(it.key());
    return out;
}
i32 e_ds_map_remove(Table *m, Object *key) {
    return m->items.remove(bytes(key)) ? 1 : failure("表中不存在指定的键");
}
void e_ds_map_reset(Table *m, const Table *source) {
    if (source)
        m->items = source->items;
    else
        m->items.clear();
}
} // extern "C"
