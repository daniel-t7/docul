import { requireNativeViewManager } from 'expo-modules-core';
import type { StyleProp, ViewStyle } from 'react-native';
import { PdfSource, toNativeSource } from './source';

export type { PdfSource } from './source';

export type PdfLoadEvent = { nativeEvent: { numberOfPages: number } };
export type PdfPageChangeEvent = { nativeEvent: { page: number } };
export type PdfErrorEvent = { nativeEvent: { code: number; message: string } };
export type PdfStrokeEvent = { nativeEvent: { page: number; strokeCount: number } };

export type DrawingTool = 'none' | 'pen' | 'highlighter' | 'eraser';

export type PdfViewProps = {
  source: PdfSource;
  maxZoom?: number;
  style?: StyleProp<ViewStyle>;
  drawingTool?: DrawingTool;
  drawingColor?: string;
  drawingWidth?: number;
  /** Increment to trigger undo — pass Date.now() or a counter */
  undoCount?: number;
  onLoadComplete?: (event: PdfLoadEvent) => void;
  onPageChange?: (event: PdfPageChangeEvent) => void;
  onError?: (event: PdfErrorEvent) => void;
  onStroke?: (event: PdfStrokeEvent) => void;
};

const NativePdfView = requireNativeViewManager('Docul', 'DoculPdfView');

export function PdfView({ source, ...props }: PdfViewProps) {
  return <NativePdfView {...props} source={toNativeSource(source)} />;
}
