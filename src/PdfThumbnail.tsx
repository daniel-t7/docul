import { requireNativeViewManager } from 'expo-modules-core';
import type { StyleProp, ViewStyle } from 'react-native';
import { PdfErrorEvent, PdfLoadEvent, PdfSource } from './PdfView';
import { toNativeSource } from './source';

export type PdfThumbnailProps = {
  source: PdfSource;
  page: number;
  style?: StyleProp<ViewStyle>;
  onLoadComplete?: (event: PdfLoadEvent) => void;
  onError?: (event: PdfErrorEvent) => void;
};

const NativePdfThumbnail = requireNativeViewManager('Docul', 'DoculThumbnailView');

export function PdfThumbnail({ source, ...props }: PdfThumbnailProps) {
  return <NativePdfThumbnail {...props} source={toNativeSource(source)} />;
}
