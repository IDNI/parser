# Print the node command of the emsdk configuration, one entry a line.
# tools.config reads EM_CONFIG, $CFGDIR and EM_NODE_JS as emcc does.
import sys

sys.path.insert(0, sys.argv[1])
from tools import config  # noqa: E402

for entry in config.NODE_JS or []:
    print(entry)
