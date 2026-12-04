'use strict';
// NordLab MCP - a small JSON Schema check for command parameters.
// It covers what the Tapir schemas use (type, required, properties,
// additionalProperties, items, enum, const, oneOf/anyOf/allOf, min/max) and
// ignores the rest, so a valid call is never refused because of a keyword it
// does not know.

function typeOf(v) {
  if (v === null) return 'null';
  if (Array.isArray(v)) return 'array';
  if (typeof v === 'number') return Number.isInteger(v) ? 'integer' : 'number';
  return typeof v;
}

function typeMatches(expected, v) {
  const actual = typeOf(v);
  if (expected === actual) return true;
  if (expected === 'number' && actual === 'integer') return true;
  return false;
}

function check(schema, value, at, errors) {
  if (!schema || typeof schema !== 'object' || errors.length >= 20) return;

  if (Array.isArray(schema.allOf)) for (const s of schema.allOf) check(s, value, at, errors);

  for (const key of ['oneOf', 'anyOf']) {
    if (!Array.isArray(schema[key]) || !schema[key].length) continue;
    const variants = schema[key].map((s) => { const e = []; check(s, value, at, e); return e; });
    if (!variants.some((e) => e.length === 0)) {
      const closest = variants.reduce((a, b) => (b.length < a.length ? b : a));
      errors.push(`${at || 'parameters'}: matches none of the ${key} variants (closest: ${closest[0]})`);
    }
  }

  if (schema.type !== undefined) {
    const types = Array.isArray(schema.type) ? schema.type : [schema.type];
    if (!types.some((t) => typeMatches(t, value))) {
      errors.push(`${at || 'parameters'}: expected ${types.join(' or ')}, got ${typeOf(value)}`);
      return;
    }
  }

  if (schema.const !== undefined && JSON.stringify(schema.const) !== JSON.stringify(value)) {
    errors.push(`${at}: must be ${JSON.stringify(schema.const)}`);
  }
  if (Array.isArray(schema.enum) && !schema.enum.some((e) => JSON.stringify(e) === JSON.stringify(value))) {
    errors.push(`${at}: must be one of ${schema.enum.map((e) => JSON.stringify(e)).join(', ')}`);
  }

  const t = typeOf(value);
  if (t === 'object') {
    const props = schema.properties || {};
    for (const req of schema.required || []) {
      if (!(req in value)) errors.push(`${at ? at + '.' : ''}${req}: required`);
    }
    for (const [k, v] of Object.entries(value)) {
      const where = at ? `${at}.${k}` : k;
      if (props[k]) check(props[k], v, where, errors);
      else if (schema.additionalProperties === false) errors.push(`${where}: unknown field`);
      else if (schema.additionalProperties && typeof schema.additionalProperties === 'object') {
        check(schema.additionalProperties, v, where, errors);
      }
    }
  } else if (t === 'array') {
    if (schema.minItems !== undefined && value.length < schema.minItems) errors.push(`${at}: needs at least ${schema.minItems} items`);
    if (schema.maxItems !== undefined && value.length > schema.maxItems) errors.push(`${at}: at most ${schema.maxItems} items`);
    if (schema.items && typeof schema.items === 'object' && !Array.isArray(schema.items)) {
      value.forEach((v, i) => check(schema.items, v, `${at}[${i}]`, errors));
    }
  } else if (t === 'number' || t === 'integer') {
    if (schema.minimum !== undefined && value < schema.minimum) errors.push(`${at}: must be >= ${schema.minimum}`);
    if (schema.maximum !== undefined && value > schema.maximum) errors.push(`${at}: must be <= ${schema.maximum}`);
  } else if (t === 'string') {
    if (schema.minLength !== undefined && value.length < schema.minLength) errors.push(`${at}: too short`);
  }
}

function validate(schema, value) {
  const errors = [];
  if (!schema) {
    // A command without an input schema takes no parameters.
    if (value && typeof value === 'object' && Object.keys(value).length) {
      errors.push('this command takes no parameters');
    }
    return errors;
  }
  check(schema, value === undefined ? {} : value, '', errors);
  return errors;
}

module.exports = { validate };
