# Every transport at once

Library `CPPActressMAS_transports`: link it, and call this once before the first connection over a network.

``` cpp
#include <transport/all/Transports.h>

cam::transports::enable_all();
```

It registers the transports that the options of the build turned on, and brings nothing for the others.
