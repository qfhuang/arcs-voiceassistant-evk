"""Minimal YAML subset loader used when PyYAML is unavailable.

Supports the subset of YAML required by the partition generator:
- indentation-based block mappings and sequences
- flow mappings (``{...}``) and flow sequences (``[...]``)
- single/double quoted strings and plain scalars
- booleans (``true``/``false``), null (``null``/``~``), integers (decimal / ``0x...`` / ``0o...`` / ``0b...``)
- line comments starting with ``#``

Intentionally minimal; aimed at ``apps/*/res/partitions.yaml`` and test fixtures.
"""

import ast


class MiniYAMLError(ValueError):
    pass


def _strip_comment(line):
    in_single = False
    in_double = False
    brace = 0
    bracket = 0
    for idx, ch in enumerate(line):
        prev = line[idx - 1] if idx > 0 else ""
        if in_single:
            if ch == "'" and prev != "\\":
                in_single = False
            continue
        if in_double:
            if ch == '"' and prev != "\\":
                in_double = False
            continue
        if ch == "'":
            in_single = True
        elif ch == '"':
            in_double = True
        elif ch == "{":
            brace += 1
        elif ch == "}" and brace > 0:
            brace -= 1
        elif ch == "[":
            bracket += 1
        elif ch == "]" and bracket > 0:
            bracket -= 1
        elif ch == "#" and brace == 0 and bracket == 0:
            if idx == 0 or line[idx - 1].isspace():
                return line[:idx].rstrip()
    return line.rstrip()


def _prepare_lines(text):
    prepared = []
    for raw in text.splitlines():
        cleaned = _strip_comment(raw)
        if not cleaned.strip():
            continue
        indent = len(cleaned) - len(cleaned.lstrip(" "))
        prepared.append((indent, cleaned.strip()))
    return prepared


def _find_top_colon(text):
    in_single = False
    in_double = False
    brace = 0
    bracket = 0
    for idx, ch in enumerate(text):
        prev = text[idx - 1] if idx > 0 else ""
        if in_single:
            if ch == "'" and prev != "\\":
                in_single = False
            continue
        if in_double:
            if ch == '"' and prev != "\\":
                in_double = False
            continue
        if ch == "'":
            in_single = True
        elif ch == '"':
            in_double = True
        elif ch == "{":
            brace += 1
        elif ch == "}" and brace > 0:
            brace -= 1
        elif ch == "[":
            bracket += 1
        elif ch == "]" and bracket > 0:
            bracket -= 1
        elif ch == ":" and brace == 0 and bracket == 0:
            return idx
    return -1


def _parse_scalar(text):
    text = text.strip()
    if not text:
        return ""
    if text[0] in ("'", '"'):
        return ast.literal_eval(text)
    lower = text.lower()
    if lower == "true":
        return True
    if lower == "false":
        return False
    if lower in ("null", "~"):
        return None
    try:
        return int(text, 0)
    except ValueError:
        return text


def _skip_ws(text, idx):
    while idx < len(text) and text[idx].isspace():
        idx += 1
    return idx


def _parse_flow_bare(text, idx):
    start = idx
    while idx < len(text) and text[idx] not in ",]}:":
        idx += 1
    token = text[start:idx].strip()
    if not token:
        raise MiniYAMLError("empty token in flow YAML")
    return _parse_scalar(token), idx


def _parse_flow_quoted(text, idx):
    quote = text[idx]
    end = idx + 1
    while end < len(text):
        if text[end] == quote and text[end - 1] != "\\":
            return ast.literal_eval(text[idx:end + 1]), end + 1
        end += 1
    raise MiniYAMLError("unterminated quoted string")


def _parse_flow_key(text, idx):
    idx = _skip_ws(text, idx)
    if idx >= len(text):
        raise MiniYAMLError("unexpected end of flow mapping")
    if text[idx] in ("'", '"'):
        return _parse_flow_quoted(text, idx)
    return _parse_flow_bare(text, idx)


def _parse_flow_value(text, idx):
    idx = _skip_ws(text, idx)
    if idx >= len(text):
        raise MiniYAMLError("unexpected end of flow value")
    if text[idx] == "{":
        return _parse_flow_map(text, idx)
    if text[idx] == "[":
        return _parse_flow_list(text, idx)
    if text[idx] in ("'", '"'):
        return _parse_flow_quoted(text, idx)
    return _parse_flow_bare(text, idx)


def _parse_flow_map(text, idx):
    obj = {}
    idx += 1
    idx = _skip_ws(text, idx)
    if idx < len(text) and text[idx] == "}":
        return obj, idx + 1
    while idx < len(text):
        key, idx = _parse_flow_key(text, idx)
        idx = _skip_ws(text, idx)
        if idx >= len(text) or text[idx] != ":":
            raise MiniYAMLError("expected ':' in flow mapping")
        idx += 1
        value, idx = _parse_flow_value(text, idx)
        obj[str(key)] = value
        idx = _skip_ws(text, idx)
        if idx < len(text) and text[idx] == ",":
            idx += 1
            continue
        if idx < len(text) and text[idx] == "}":
            return obj, idx + 1
        raise MiniYAMLError("expected ',' or '}' in flow mapping")
    raise MiniYAMLError("unterminated flow mapping")


def _parse_flow_list(text, idx):
    items = []
    idx += 1
    idx = _skip_ws(text, idx)
    if idx < len(text) and text[idx] == "]":
        return items, idx + 1
    while idx < len(text):
        value, idx = _parse_flow_value(text, idx)
        items.append(value)
        idx = _skip_ws(text, idx)
        if idx < len(text) and text[idx] == ",":
            idx += 1
            continue
        if idx < len(text) and text[idx] == "]":
            return items, idx + 1
        raise MiniYAMLError("expected ',' or ']' in flow list")
    raise MiniYAMLError("unterminated flow list")


def _parse_value(text):
    text = text.strip()
    if not text:
        return ""
    if text[0] == "{":
        value, pos = _parse_flow_map(text, 0)
        pos = _skip_ws(text, pos)
        if pos != len(text):
            raise MiniYAMLError("trailing content after flow mapping")
        return value
    if text[0] == "[":
        value, pos = _parse_flow_list(text, 0)
        pos = _skip_ws(text, pos)
        if pos != len(text):
            raise MiniYAMLError("trailing content after flow list")
        return value
    return _parse_scalar(text)


def _split_key_value(text):
    pos = _find_top_colon(text)
    if pos < 0:
        raise MiniYAMLError("expected key/value mapping")
    key = text[:pos].strip()
    if not key:
        raise MiniYAMLError("empty mapping key")
    if key[0] in ("'", '"'):
        key = ast.literal_eval(key)
    return str(key), text[pos + 1:].strip()


def _looks_like_mapping_item(text):
    if not text:
        return False
    if text[0] in ("{", "[", "'", '"'):
        return False
    return _find_top_colon(text) >= 0


def _parse_mapping(lines, idx, indent):
    obj = {}
    while idx < len(lines):
        cur_indent, content = lines[idx]
        if cur_indent < indent:
            break
        if cur_indent > indent:
            raise MiniYAMLError("unexpected indentation in mapping")
        if content.startswith("- "):
            break
        key, rest = _split_key_value(content)
        idx += 1
        if rest == "":
            if idx < len(lines) and lines[idx][0] > cur_indent:
                value, idx = _parse_node(lines, idx, lines[idx][0])
            else:
                value = None
        else:
            value = _parse_value(rest)
        obj[key] = value
    return obj, idx


def _parse_sequence(lines, idx, indent):
    items = []
    while idx < len(lines):
        cur_indent, content = lines[idx]
        if cur_indent < indent:
            break
        if cur_indent != indent or not content.startswith("- "):
            break
        item_text = content[2:].strip()
        idx += 1
        if item_text == "":
            if idx < len(lines) and lines[idx][0] > cur_indent:
                item, idx = _parse_node(lines, idx, lines[idx][0])
            else:
                item = None
        elif _looks_like_mapping_item(item_text):
            key, rest = _split_key_value(item_text)
            item = {}
            if rest == "":
                if idx < len(lines) and lines[idx][0] > cur_indent:
                    value, idx = _parse_node(lines, idx, lines[idx][0])
                else:
                    value = None
            else:
                value = _parse_value(rest)
            item[key] = value
            if idx < len(lines) and lines[idx][0] > cur_indent:
                extra, idx = _parse_mapping(lines, idx, lines[idx][0])
                item.update(extra)
        else:
            item = _parse_value(item_text)
            if idx < len(lines) and lines[idx][0] > cur_indent:
                raise MiniYAMLError("unexpected nested block after scalar list item")
        items.append(item)
    return items, idx


def _parse_node(lines, idx, indent):
    if idx >= len(lines):
        raise MiniYAMLError("unexpected end of YAML")
    cur_indent, content = lines[idx]
    if cur_indent != indent:
        raise MiniYAMLError("indentation mismatch")
    if content.startswith("- "):
        return _parse_sequence(lines, idx, indent)
    return _parse_mapping(lines, idx, indent)


def safe_load(text):
    if hasattr(text, "read"):
        text = text.read()
    if isinstance(text, bytes):
        text = text.decode("utf-8")
    lines = _prepare_lines(text)
    if not lines:
        return None
    value, idx = _parse_node(lines, 0, lines[0][0])
    if idx != len(lines):
        raise MiniYAMLError("trailing YAML content")
    return value
