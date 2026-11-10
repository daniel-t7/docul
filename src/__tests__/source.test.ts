import { toNativeSource } from '../source';

describe('toNativeSource', () => {
  it('wraps a string source as { uri }', () => {
    expect(toNativeSource('file:///tmp/a.pdf')).toEqual({
      uri: 'file:///tmp/a.pdf',
    });
    expect(toNativeSource('https://example.com/a.pdf')).toEqual({
      uri: 'https://example.com/a.pdf',
    });
  });

  it('passes object sources through unchanged', () => {
    const source = {
      uri: 'https://example.com/a.pdf',
      headers: { Authorization: 'Bearer token' },
      password: 'secret',
    };
    expect(toNativeSource(source)).toBe(source);
  });

  it('preserves inline data and password', () => {
    const source = { data: 'JVBERi0=', password: 'pw' };
    expect(toNativeSource(source)).toEqual(source);
  });

  it('accepts an empty object', () => {
    expect(toNativeSource({})).toEqual({});
  });
});
