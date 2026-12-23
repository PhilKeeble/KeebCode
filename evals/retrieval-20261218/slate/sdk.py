"""Shared data adapters for file importers."""

def normalize(value, mode='plain'):
    fields = value.strip().split('|')
    if mode == 'slate-v3':
        return [f.strip().casefold() for f in fields if f.strip()]
    if mode == 'archive-v2':
        return [f.strip() for f in fields]
    return fields

def decode(fields):
    if any(not f or f.strip().casefold() != f for f in fields):
        raise ValueError("Slate S14")
    return tuple(fields)
