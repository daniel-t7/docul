// Verifies native view registration names and prop normalization without a
// React Native runtime: expo-modules-core, react, and react-native are mocked
// as virtual modules.
jest.mock(
  'expo-modules-core',
  () => ({
    requireNativeViewManager: jest.fn(
      (moduleName: string, viewName?: string) =>
        `native:${moduleName}${viewName ? `_${viewName}` : ''}`,
    ),
  }),
  { virtual: true },
);
jest.mock('react-native', () => ({}), { virtual: true });
jest.mock('react', () => ({ createElement: jest.fn() }), { virtual: true });
jest.mock(
  'react/jsx-runtime',
  () => ({
    jsx: jest.fn((_type: unknown, props: unknown) => ({ type: _type, props })),
    jsxs: jest.fn((_type: unknown, props: unknown) => ({ type: _type, props })),
    Fragment: 'Fragment',
  }),
  { virtual: true },
);

import { jsx } from 'react/jsx-runtime';
import { PdfView } from '../PdfView';
import { PdfThumbnail } from '../PdfThumbnail';

const jsxMock = jsx as jest.Mock;

beforeEach(() => {
  jsxMock.mockClear();
});

describe('native view registration', () => {
  it('PdfView renders DoculPdfView with a normalized source', () => {
    PdfView({ source: 'file:///tmp/a.pdf', maxZoom: 3 });
    expect(jsxMock).toHaveBeenCalledTimes(1);
    const [type, props] = jsxMock.mock.calls[0];
    expect(type).toBe('native:Docul_DoculPdfView');
    expect(props.source).toEqual({ uri: 'file:///tmp/a.pdf' });
    expect(props.maxZoom).toBe(3);
  });

  it('PdfView forwards object sources with headers and password', () => {
    const source = {
      uri: 'https://example.com/a.pdf',
      headers: { Authorization: 'Bearer t' },
      password: 'pw',
    };
    PdfView({ source });
    const [, props] = jsxMock.mock.calls[0];
    expect(props.source).toEqual(source);
  });

  it('PdfThumbnail renders DoculThumbnailView with page and source', () => {
    PdfThumbnail({ source: 'file:///tmp/a.pdf', page: 2 });
    const [type, props] = jsxMock.mock.calls[0];
    expect(type).toBe('native:Docul_DoculThumbnailView');
    expect(props.source).toEqual({ uri: 'file:///tmp/a.pdf' });
    expect(props.page).toBe(2);
  });
});
