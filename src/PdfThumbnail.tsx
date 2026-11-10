import { requireNativeViewManager } from 'expo-modules-core';
import React from 'react';
import { StyleProp, ViewStyle } from 'react-native';
import { PdfErrorEvent, PdfLoadEvent, PdfSource } from './PdfView';

export type PdfThumbnailProps = {
  source: PdfSource;
  page: number;
  style?: StyleProp<ViewStyle>;
  onLoadComplete?: (event: PdfLoadEvent) => void;
  onError?: (event: PdfErrorEvent) => void;
};

const NativePdfThumbnail = requireNativeViewManager('DoculThumbnailView');

export function PdfThumbnail({ source, ...props }: PdfThumbnailProps) {
  const nativeSource = typeof source === 'string' ? { uri: source } : source;
  return <NativePdfThumbnail {...props} source={nativeSource} />;
}
