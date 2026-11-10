import { requireNativeViewManager } from 'expo-modules-core';
import React from 'react';
import { StyleProp, ViewStyle } from 'react-native';

export type PdfSource =
  | string
  | {
      uri?: string;
      data?: string;
      headers?: Record<string, string>;
      password?: string;
    };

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

const NativePdfView = requireNativeViewManager('DoculPdfView');

export function PdfView({ source, ...props }: PdfViewProps) {
  const nativeSource = typeof source === 'string' ? { uri: source } : source;
  return <NativePdfView {...props} source={nativeSource} />;
}
