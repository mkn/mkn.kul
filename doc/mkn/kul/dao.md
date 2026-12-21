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

## `MKN_KUL_DAO_FN` (`mkn/kul/dao/fn.hpp`)

For a function template, where `{args...}` cannot be deduced: `MKN_KUL_DAO_FN(ret, fn, Dao)` writes
`ret fn(first, args...)`, which builds `Dao{args...}` and calls `fn(Dao const&)`. `ret` is the
return type with any attributes and specifiers (`[[nodiscard]] int`, `constexpr void`);
`decltype(auto)` returns what `fn` returns, a reference as one.

- `Dao{args...}` is aggregate initialization: the members in order, missing trailing ones defaulted.
- `Dao` may be a template name, its arguments deduced from the braces (C++20 aggregate deduction, or
  deduction guides): it cannot be parenthesised in the macro.
- The overload is not used when the first argument already is a `Dao`.
- A DAO of DAOs takes its leaves flat, the nodes filled by brace elision: `fn(Placed const&)` with
  `Placed{Extent x, y; int extra}` is callable as `fn(0, 2, 0, 3)`. `-Wmissing-braces` (clang's
  `-Wall`, gcc's when enabled) flags elision: the overload is written between
  `MKN_KUL_DAO_ELISION_BEGIN` and `MKN_KUL_DAO_ELISION_END` (`MKN_KUL_DISABLE_WARNING`,
  `lang/cpp/compiler/def/warning.hpp`), which silence it, as other code filling a DAO flat can be
  (a forwarding constructor).

## Reading: `mkn/kul/dao/yaml.hpp`

`fields()` is the schema: `dao::read<D>(node, where)` checks and converts in one pass. Unknown and
duplicate keys, a missing `dao::required` one, the wrong shape and a failed check are errors naming
where (`mkn.yaml:profile[0].env[0].value: required`).

```cpp
dao::kv{"name", self.name, dao::required}            // must be given
dao::kv{"if_arg", self.if_arg, dao::optional, check} // check(value, where) throws
static void check(D const&, std::string const& where); // across fields, after them
```

| Member | Reads |
|---|---|
| `std::string` | a scalar |
| `bool`, integers, floats | `true` / `false`; range checked (floats: also `.inf`, `.nan`) |
| enums | a name in `dao::names<E>` (`static constexpr std::string_view of[]`) |
| `std::vector<T>` | a sequence; for strings a scalar is its lines too |
| `std::optional<T>` | `T` when given; a member initializer is the default when missing |
| a DAO | a map |
| `dao::entries<T>` | a map of any keys, in order |
| `std::variant<Ts...>` | the first alternative the node's shape fits (a map: a DAO or `entries`) |
| `dao::text<T>` | a scalar as written: parsed now, unless it uses `${...}` |
| `dao::OneOf<Mode, Ds...>` | a map: `mode`, a name of `Mode`, and that mode's DAO's fields beside it |

### Fields by mode

A field read only while an enum read before it has one value: `dao::when` as its need. Given while
the enum has another value it is an error naming both (`amr.tagging: only with refinement:
tagging`); not read, it keeps its member initializer.

```cpp
dao::kv{"refinement", self.refinement},                                   // an enum
dao::kv{"tagging", self.tagging, dao::when{self.refinement, Refinement::tagging}},
dao::kv{"boxes", self.boxes, dao::when{self.refinement, Refinement::boxes, dao::required}},
```

An option whose modes each have their own parameters is a `dao::OneOf<Mode, Ds...>`
(`mkn/kul/dao/one_of.hpp`): a DAO per name of `Mode`, in its order.

```cpp
using Electrons = dao::OneOf<Closure, Isothermal, Polytropic>;
Electrons electrons = Electrons::of<Closure::isothermal>({.Te = .1}); // electrons: {mode: isothermal, Te: .1}
electrons([](auto const& closure) { /* the active mode's DAO */ });
```

| Member | What |
|---|---|
| `mode` | the active mode |
| `of<m>(dao)`, `set<m>(dao)` | `m`'s DAO held and active |
| `select(name)` | the active mode by name; another throws naming `names<Mode>::of` |
| `get<m>()`, `holds<m>()` | `m`'s DAO (throws if not held), whether it is held |
| `operator()(fn)` | `fn(the active DAO)`, one return type for every mode |

More than the active mode's DAO may be held, so the mode can change at run time. Read, a mode's DAO
held already gives the defaults of the fields not given.

`dao::parse(s, t, where)` converts text to each of those values: YAML's scalars, bon's values and
resolved properties alike.

## Stages: as written, resolved

```cpp
template <dao::Spec S = dao::val>
struct Job {
  template <dao::Spec O> using with = Job<O>;
  dao::typed<S, unsigned short> jobs = dao::initial<S, unsigned short>(1);
  ...
};
auto const written = dao::read<Job<dao::written>>(node, "job.yaml");  // jobs: ${n} kept
Job<> const job = dao::resolve(written, resolver);                      // jobs: an integer
```

`dao::typed<S, T>` is `text<T>` in `dao::written`, `T` resolved: a file is read as written (its
properties resolve in its own context), the resolved DAO is what is used and encoded (bon, CBOR),
with its types. `dao::resolve` walks both DAOs' fields: each `text<T>` by `get(resolver)`, nested
DAOs, lists, optionals, entries and variants in turn, the rest copied. A member written in every
mode (a fixed `text<T>` or `Inner<dao::written>`) is resolved too: its value set, its raw kept. An
absent optional stays absent. `dao::initial<S>(v)` is a
default in either stage. In YAML's flow style (`{n: ${x}}`) a property is quoted.

## Command lines: `mkn/kul/dao/cli.hpp`

`dao::cli::parse<D>(argc, argv)` fills a DAO whose `static auto options(auto& self)` lists each
option's spelling beside its member: `cli::opt{'t', "threads", self.threads, "help"}`, one
`cli::commands<E>{self.commands}` (bare words, an enum named in `dao::names<E>`, any order) and
one `cli::rest{self.rest}` (the words after `--`). The member's type is the option's kind:

| Member | Option |
|---|---|
| `bool` | a flag |
| `cli::count` | a flag counted (`-vv`; `opt`'s `most` the times allowed) |
| `std::optional<T>` | a required value: the rest of its cluster or the next word |
| `cli::maybe<T>` | an optional value: the rest of its cluster or the next word only if a `T` (`-O2`, `-t 8`; `-t build` gives none) |
| `cli::maybe<std::string>` | an optional string: the next word unless an option or a command, never a cluster's rest |

Short options cluster: `-dtKa x` is `d`, `t`, `K` (their rest is no value of theirs) and `a`
taking `x`. `-x=v` and `--name=v` always give a value. Errors (`dao::Exception`) name the
argument: unknown ones, a value missing or of the wrong type, given too often, `=` on a flag.
