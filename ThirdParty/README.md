# Third-party libraries

Git submodules, each on a release of its own project:

``` bash
git submodule update --init --depth 1   # about 20 MB; a recursive clone downloads about 180 MB
```

| Folder | Library | Version | Licence | Used by |
|---|---|---|---|---|
| `json/` | [nlohmann/json](https://github.com/nlohmann/json) | 3.12.0 | MIT | the library: the contents, the states |
| `ordered-map/` | [Tessil/ordered-map](https://github.com/Tessil/ordered-map) | 1.2.0 | MIT | the library: the agents, in the order they were added |
| `doctest/` | [doctest/doctest](https://github.com/doctest/doctest) | 2.5.3 | MIT | the tests only |

To take another release, inside its folder: `git fetch --depth 1 origin tag <tag>`, then `git checkout <tag>`; commit the
submodule here.

The other dependencies are fetched by CMake or come from the system: [docs/DEPENDENCIES.md](../docs/DEPENDENCIES.md).
