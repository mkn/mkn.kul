# `mkn/kul/dao.hpp` — DAOs

**Namespace:** `mkn::kul::dao`

A DAO is a plain parameter set (an aggregate). One definition serves every storage mode:

| Mode | Members | Use |
|---|---|---|
| `dao::val` | values | owns its data: stored, queued, sent |
| `dao::ref` | `T&` | a view that can change the value it came from |
| `dao::crt` | `T const&` | a read only view |

A view is a function parameter only, never kept: it refers to whatever built it. Members that are
trivially copyable and 8 bytes or less (enums, `bool`, integers, pointers) are values in every
mode.

```cpp
template <Spec S, typename T> using of;      // T, T& or T const& for S
template <Spec S, typename T> using list;    // of<S, std::vector<T>>, std::string for char
template <Spec S> using string = list<S, char>;

template <typename T> struct kv { char const* name; T& value; };
template <typename T> concept Dao;           // T::fields(t)
template <typename T> concept Moded;         // a Dao with T::with<val>
template <Spec O> auto as(Moded auto& dao);  // dao in mode O
```

## Defining one

```cpp
template <dao::Spec S = dao::val>
struct CompileDAO {
  template <dao::Spec O>
  using with = CompileDAO<O>;

  dao::string<S> compiler = {}, in = {};
  dao::list<S, std::string> args = {};
  Mode mode = Mode::NONE;

  static auto fields(auto& self);  // its one member list
  template <dao::Spec O>
    requires(O.mode != dao::Mode::ref)
  operator CompileDAO<O>() const { return dao::as<O>(*this); }
  template <dao::Spec O>
  operator CompileDAO<O>() { return dao::as<O>(*this); }
};
using CompileDAO_crt = CompileDAO<dao::crt>;

template <dao::Spec S>
auto CompileDAO<S>::fields(auto& self) {
  return std::tuple{dao::kv{"compiler", self.compiler}, dao::kv{"in", self.in},
                    dao::kv{"args", self.args}, dao::kv{"mode", self.mode}};
}
```

`fields` lists the members in order, with their names: `as` builds the DAO in another mode from it.
Members need not follow the mode: one declared `std::string` is owned in every mode, one declared
`std::string const&` is a reference in every mode. A DAO without modes (no `with`) is still a
`Dao`.
A function takes the view, `void compile(CompileDAO_crt dao)`, and is called with a value
(`compile(job)`), positional braces (`compile({c, in, args})`) or designated ones. A non const value
also converts to `dao::ref`, a const one does not compile. A view converts to `dao::val` as an
owning copy.

## `MKN_KUL_DAO_FN`, `MKN_KUL_DAO_RET_FN`

For a function template, where `{args...}` cannot be deduced: `MKN_KUL_DAO_FN(spec, fn, Dao)` writes
`spec auto fn(first, args...)`, which builds `Dao{args...}` and calls `fn(Dao const&)`.
`MKN_KUL_DAO_RET_FN` is the same, `[[nodiscard]]`; `fn` returning `void` is a compile error.

- `Dao{args...}` is aggregate initialization: the members in order, missing trailing ones defaulted.
- `Dao` may be a template name, its arguments deduced from the braces (C++20 aggregate deduction):
  it cannot be parenthesised in the macro.
- The overload is not used when the first argument already is a `Dao`.
