# `mkn/kul/yaml/query.hpp` — YAML walks and queries

**Namespace:** `mkn::kul::yaml`

Walks and queries over `YAML::Node`s, yielded one at a time by a [Generator](../generator.md):
nothing is kept unless the caller collects it. A walk or a query yields nodes, steps pick keys and
split values, a sink takes the first or collects. Values keep where they came from
(`Found::origin`), so the caller converts them in that context. Its own header: coroutines are kept
out of `yaml.hpp`.

```cpp
template <typename Origin = std::monostate, typename Value = YAML::Node>
struct Found { Value value; Origin origin{}; };

// the maps of nodes (a YAML sequence or any range of nodes) linked from the one named start;
//  throws Exception on a cycle or a missing name
Generator<YAML::Node> chain(Nodes nodes, std::string start, std::string name_key,
                            std::function<std::string(YAML::Node const&)> link);
Generator<YAML::Node> chain(Nodes nodes, std::string start,
                            std::string name_key = "name", std::string link_key = "parent");

// the nodes a path names under root
Generator<YAML::Node> query(YAML::Node root, std::string path);
```

| Step / sink | From | To |
|---|---|---|
| `From<Origin>{o}` | nodes | `Found<Origin>`, origin `o` |
| `Extract{key}` | nodes or `Found` | `Found` of each value's `key`, where it has one |
| `Lines{}` | `Found` | `Found<O, std::string>`: a scalar's lines, a sequence's scalars' lines |
| `Args{}` | `Found<O, std::string>` | each split as command line arguments (`cli::asArgs`) |
| `Entries{}` | `Found` | `Found<O, Entry>`: a map's entries (`key`, `value`), in order |
| `When{pred}` | `Found<O, Entry>` | the entries whose `pred(key)` is true, e.g. those for this build |
| `Values{}` | `Found<O, Entry>` | `Found` of the entries' values |
| `First{}` | any | `std::optional`: the first value, the walk stops there |
| `Collect{}` | any | `std::vector` of every value |
| `Unique{}` | any | `std::vector`, each value once in order (a `Found` by its value) |

```cpp
auto const incs = yaml::chain(root["profile"], "test") | yaml::Extract{"inc"} | yaml::Lines{}
                | yaml::Unique{};                               // test's, then its parents'
auto const test = yaml::chain(root["profile"], "test") | yaml::Extract{"test"} | yaml::First{};
for (auto const& n : yaml::query(root, "profile[name=test].inc")) use(n);  // nothing kept
```

## Paths

| Segment | Names |
|---|---|
| `key` | a map's value for `key` |
| `*` | every child of a map or a sequence |
| `[i]` | a sequence's `i`'th |
| `[key=value]` | a sequence's maps whose `key` is `value` |

Segments are separated by `.`; `\` escapes `.` `[` `]` `=` `\` in keys:
`property.mkn\.kul\.version`. A path naming nothing yields nothing; a malformed one throws
`Exception` (a `]` without `[`, a missing `]`, `[]`, a non numeric index, an escape at the end).

- Access is const only: a missing key is never created in the tree.
- `link` lets the caller resolve a link before it is followed (properties, another file).
- A yielded value lives until the walk resumes: copy it (or `Collect`) to keep it.
