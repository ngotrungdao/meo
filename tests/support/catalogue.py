"""Compose product-owned test inventories without duplicating command metadata."""
import json
from pathlib import Path


def load_catalogue(path, root=None, active=()):
    path = Path(path).resolve()
    root = Path(root).resolve() if root else path.parents[1]
    if not path.is_relative_to(root):
        raise ValueError('inventory outside repository: ' + str(path))
    if path in active:
        raise ValueError('cyclic test inventory include: ' + str(path))
    data = json.loads(path.read_text(encoding='utf8'))
    if data.get('schema') != 1:
        raise ValueError('unsupported test inventory: ' + str(path))
    entries = list(data['entries'])
    for name in data.get('includes', []):
        entries.extend(load_catalogue(path.parent / name, root, (*active, path)))
    ids = [entry['id'].casefold() for entry in entries]
    if len(ids) != len(set(ids)):
        raise ValueError('duplicate command across product inventories')
    return entries
