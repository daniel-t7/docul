import { Asset } from 'expo-asset';
import { useEffect, useState } from 'react';
import {
  StyleSheet,
  Text,
  View,
  TouchableOpacity,
  SafeAreaView,
  StatusBar,
} from 'react-native';
import { PdfView, DrawingTool } from 'docul-sdk';

const COLORS = [
  { label: 'Black', value: '#1C1C1E' },
  { label: 'Yellow', value: '#FFD60A' },
  { label: 'Orange', value: '#FF9F0A' },
  { label: 'Red', value: '#FF453A' },
  { label: 'Green', value: '#30D158' },
  { label: 'Blue', value: '#0A84FF' },
];

const STROKE_WIDTHS = [
  { label: 'S', value: 2 },
  { label: 'M', value: 5 },
  { label: 'L', value: 10 },
];

export default function App() {
  const [uri, setUri] = useState<string | undefined>();
  const [status, setStatus] = useState<string>('Loading PDF…');
  const [error, setError] = useState<string | null>(null);

  // Viewer state
  const [pageCount, setPageCount] = useState<number>(0);
  const [currentPage, setCurrentPage] = useState<number>(0);

  // Drawing state
  const [activeTool, setActiveTool] = useState<DrawingTool>('none');
  const [selectedColor, setSelectedColor] = useState<string>('#FFD60A');
  const [strokeWidth, setStrokeWidth] = useState<number>(5);
  const [undoTrigger, setUndoTrigger] = useState<number>(0);

  useEffect(() => {
    let mounted = true;
    Asset.fromModule(require('./assets/hello.pdf'))
      .downloadAsync()
      .then((asset) => {
        const resolved = asset.localUri ?? asset.uri;
        if (mounted) {
          setUri(resolved);
          setStatus('Document ready');
        }
      })
      .catch((e) => {
        if (mounted) setError(String(e));
      });
    return () => {
      mounted = false;
    };
  }, []);

  const handleToolSelect = (tool: DrawingTool) => {
    if (activeTool === tool) {
      setActiveTool('none'); // Toggle off -> back to scroll/read mode
    } else {
      setActiveTool(tool);
      // Auto-pick sensible defaults per tool
      if (tool === 'highlighter' && selectedColor === '#1C1C1E') {
        setSelectedColor('#FFD60A');
      } else if (tool === 'pen' && selectedColor === '#FFD60A') {
        setSelectedColor('#0A84FF');
      }
    }
  };

  return (
    <SafeAreaView style={styles.safeArea}>
      <StatusBar barStyle="dark-content" backgroundColor="#F2F2F7" />

      {/* Top Header */}
      <View style={styles.header}>
        <View style={styles.headerLeft}>
          <Text style={styles.title}>docul</Text>
          <View style={styles.badge}>
            <Text style={styles.badgeText}>
              {pageCount > 0 ? `${currentPage + 1} / ${pageCount}` : '…'}
            </Text>
          </View>
        </View>

        {/* Undo button */}
        <TouchableOpacity
          style={styles.headerActionBtn}
          onPress={() => setUndoTrigger((c) => c + 1)}
          activeOpacity={0.7}
        >
          <Text style={styles.headerActionText}>↶ Undo</Text>
        </TouchableOpacity>
      </View>

      {/* Primary Toolbar: Tool Selection */}
      <View style={styles.toolbar}>
        <TouchableOpacity
          style={[styles.toolBtn, activeTool === 'none' && styles.toolBtnActive]}
          onPress={() => setActiveTool('none')}
        >
          <Text style={styles.toolIcon}>🖐</Text>
          <Text style={[styles.toolLabel, activeTool === 'none' && styles.toolLabelActive]}>
            View
          </Text>
        </TouchableOpacity>

        <TouchableOpacity
          style={[styles.toolBtn, activeTool === 'pen' && styles.toolBtnActive]}
          onPress={() => handleToolSelect('pen')}
        >
          <Text style={styles.toolIcon}>✏️</Text>
          <Text style={[styles.toolLabel, activeTool === 'pen' && styles.toolLabelActive]}>
            Pen
          </Text>
        </TouchableOpacity>

        <TouchableOpacity
          style={[styles.toolBtn, activeTool === 'highlighter' && styles.toolBtnActive]}
          onPress={() => handleToolSelect('highlighter')}
        >
          <Text style={styles.toolIcon}>🖍</Text>
          <Text style={[styles.toolLabel, activeTool === 'highlighter' && styles.toolLabelActive]}>
            Highlight
          </Text>
        </TouchableOpacity>

        <TouchableOpacity
          style={[styles.toolBtn, activeTool === 'eraser' && styles.toolBtnActive]}
          onPress={() => handleToolSelect('eraser')}
        >
          <Text style={styles.toolIcon}>🧹</Text>
          <Text style={[styles.toolLabel, activeTool === 'eraser' && styles.toolLabelActive]}>
            Eraser
          </Text>
        </TouchableOpacity>
      </View>

      {/* Secondary Bar: Color & Width Palette (when Pen or Highlighter is active) */}
      {activeTool !== 'none' && activeTool !== 'eraser' && (
        <View style={styles.paletteBar}>
          {/* Colors */}
          <View style={styles.colorRow}>
            {COLORS.map((c) => (
              <TouchableOpacity
                key={c.value}
                onPress={() => setSelectedColor(c.value)}
                style={[
                  styles.colorDot,
                  { backgroundColor: c.value },
                  selectedColor === c.value && styles.colorDotSelected,
                ]}
              />
            ))}
          </View>

          {/* Stroke Width Selector */}
          <View style={styles.widthRow}>
            {STROKE_WIDTHS.map((w) => (
              <TouchableOpacity
                key={w.label}
                onPress={() => setStrokeWidth(w.value)}
                style={[
                  styles.widthBtn,
                  strokeWidth === w.value && styles.widthBtnActive,
                ]}
              >
                <Text
                  style={[
                    styles.widthBtnText,
                    strokeWidth === w.value && styles.widthBtnTextActive,
                  ]}
                >
                  {w.label}
                </Text>
              </TouchableOpacity>
            ))}
          </View>
        </View>
      )}

      {/* Mode hint indicator */}
      <View style={styles.modeBar}>
        <Text style={styles.modeText}>
          {activeTool === 'none'
            ? '📖 Reading mode (scroll & pinch-zoom active)'
            : activeTool === 'pen'
            ? '✏️ Drawing mode (tap and drag to write)'
            : activeTool === 'highlighter'
            ? '🖍 Highlighter mode (translucent markup)'
            : '🧹 Eraser mode (rub over strokes to delete)'}
        </Text>
      </View>

      {error ? <Text style={styles.errorBanner}>{error}</Text> : null}

      {/* PDF View Container */}
      <View style={styles.pdfContainer}>
        {uri ? (
          <PdfView
            source={{ uri }}
            style={styles.pdf}
            drawingTool={activeTool}
            drawingColor={selectedColor}
            drawingWidth={strokeWidth}
            undoCount={undoTrigger}
            onLoadComplete={(e) => {
              setPageCount(e.nativeEvent.numberOfPages);
              setStatus(`Loaded ${e.nativeEvent.numberOfPages} pages`);
            }}
            onPageChange={(e) => {
              setCurrentPage(e.nativeEvent.page);
            }}
            onError={(e) => {
              setError(`Error [${e.nativeEvent.code}]: ${e.nativeEvent.message}`);
            }}
          />
        ) : (
          <View style={styles.centerLoading}>
            <Text style={styles.loadingText}>{status}</Text>
          </View>
        )}
      </View>
    </SafeAreaView>
  );
}

const styles = StyleSheet.create({
  safeArea: {
    flex: 1,
    backgroundColor: '#F2F2F7',
  },
  header: {
    flexDirection: 'row',
    alignItems: 'center',
    justifyContent: 'space-between',
    paddingHorizontal: 16,
    paddingVertical: 10,
    backgroundColor: '#FFFFFF',
    borderBottomWidth: StyleSheet.hairlineWidth,
    borderBottomColor: '#D1D1D6',
  },
  headerLeft: {
    flexDirection: 'row',
    alignItems: 'center',
    gap: 10,
  },
  title: {
    fontSize: 20,
    fontWeight: '700',
    color: '#000000',
    letterSpacing: -0.4,
  },
  badge: {
    backgroundColor: '#E5E5EA',
    paddingHorizontal: 8,
    paddingVertical: 3,
    borderRadius: 6,
  },
  badgeText: {
    fontSize: 12,
    fontWeight: '600',
    color: '#3A3A3C',
  },
  headerActionBtn: {
    backgroundColor: '#F2F2F7',
    paddingHorizontal: 12,
    paddingVertical: 6,
    borderRadius: 8,
    borderWidth: 1,
    borderColor: '#E5E5EA',
  },
  headerActionText: {
    fontSize: 14,
    fontWeight: '600',
    color: '#007AFF',
  },
  toolbar: {
    flexDirection: 'row',
    justifyContent: 'space-around',
    paddingVertical: 8,
    backgroundColor: '#FFFFFF',
    borderBottomWidth: StyleSheet.hairlineWidth,
    borderBottomColor: '#D1D1D6',
  },
  toolBtn: {
    alignItems: 'center',
    paddingVertical: 6,
    paddingHorizontal: 14,
    borderRadius: 10,
    backgroundColor: '#F2F2F7',
    minWidth: 70,
  },
  toolBtnActive: {
    backgroundColor: '#007AFF',
  },
  toolIcon: {
    fontSize: 18,
    marginBottom: 2,
  },
  toolLabel: {
    fontSize: 11,
    fontWeight: '600',
    color: '#3A3A3C',
  },
  toolLabelActive: {
    color: '#FFFFFF',
  },
  paletteBar: {
    flexDirection: 'row',
    alignItems: 'center',
    justifyContent: 'space-between',
    paddingHorizontal: 16,
    paddingVertical: 8,
    backgroundColor: '#FAFAFA',
    borderBottomWidth: StyleSheet.hairlineWidth,
    borderBottomColor: '#E5E5EA',
  },
  colorRow: {
    flexDirection: 'row',
    gap: 10,
    alignItems: 'center',
  },
  colorDot: {
    width: 26,
    height: 26,
    borderRadius: 13,
    borderWidth: 2,
    borderColor: '#FFFFFF',
    elevation: 2,
    shadowColor: '#000',
    shadowOffset: { width: 0, height: 1 },
    shadowOpacity: 0.2,
    shadowRadius: 1.5,
  },
  colorDotSelected: {
    borderColor: '#007AFF',
    transform: [{ scale: 1.2 }],
  },
  widthRow: {
    flexDirection: 'row',
    gap: 6,
  },
  widthBtn: {
    width: 30,
    height: 30,
    borderRadius: 15,
    backgroundColor: '#E5E5EA',
    alignItems: 'center',
    justifyContent: 'center',
  },
  widthBtnActive: {
    backgroundColor: '#007AFF',
  },
  widthBtnText: {
    fontSize: 12,
    fontWeight: '700',
    color: '#3A3A3C',
  },
  widthBtnTextActive: {
    color: '#FFFFFF',
  },
  modeBar: {
    paddingHorizontal: 16,
    paddingVertical: 4,
    backgroundColor: '#E5E5EA',
  },
  modeText: {
    fontSize: 11,
    color: '#636366',
    textAlign: 'center',
  },
  pdfContainer: {
    flex: 1,
    backgroundColor: '#D1D1D6',
  },
  pdf: {
    flex: 1,
  },
  centerLoading: {
    flex: 1,
    alignItems: 'center',
    justifyContent: 'center',
  },
  loadingText: {
    fontSize: 14,
    color: '#636366',
  },
  errorBanner: {
    backgroundColor: '#FF3B30',
    color: '#FFFFFF',
    fontSize: 12,
    paddingHorizontal: 12,
    paddingVertical: 6,
    textAlign: 'center',
  },
});
