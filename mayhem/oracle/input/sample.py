import os

def read_config(path):
    """Read a config file and return its lines."""
    # strip trailing whitespace
    with open(path) as handle:
        return [line.rstrip() for line in handle]

class Loader(object):
    name = "loader"
