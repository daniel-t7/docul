import { requireNativeViewManager } from 'expo-modules-core';
import type { StyleProp, ViewStyle } from 'react-native';
import { PdfSource, toNativeSource } from './source';

export type { PdfSource } from './source';

export type PdfLoadEvent = { nativeEvent: { numberOfPages: number } };
export type PdfPageChangeEvent = { nativeEvent: { page: number } };
// Core error codes pass through unchanged (2 file, 3 format, 4 password,
// 6 page, 104 page out of range, ...). Bridge-level codes: 200 network,
// 201 cancelled, 202 invalid response, 203 cache.
export type PdfErrorEvent = { nativeEvent: { code: number; message: string } };

export type PdfViewProps = {
  source: PdfSource;
  maxZoom?: number;
  style?: StyleProp<ViewStyle>;
  onLoadComplete?: (event: PdfLoadEvent) => void;
  onPageChange?: (event: PdfPageChangeEvent) => void;
  onError?: (event: PdfErrorEvent) => void;
};

const NativePdfView = requireNativeViewManager('Docul', 'DoculPdfView');

export function PdfView({ source, ...props }: PdfViewProps) {
  return <NativePdfView {...props} source={toNativeSource(source)} />;
}
