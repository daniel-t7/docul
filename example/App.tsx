import { Asset } from 'expo-asset';
import { useEffect, useState } from 'react';
import { StyleSheet, Text, View } from 'react-native';
import { PdfView } from 'docul';

export default function App() {
  const [uri, setUri] = useState<string | undefined>();
  const [status, setStatus] = useState<string>('Loading asset…');
  const [error, setError] = useState<string | null>(null);

  useEffect(() => {
    let mounted = true;
    Asset.fromModule(require('./assets/hello.pdf'))
      .downloadAsync()
      .then((asset) => {
        const resolved = asset.localUri ?? asset.uri;
        console.log('[docul] asset.localUri:', asset.localUri);
        console.log('[docul] asset.uri:', asset.uri);
        if (mounted) {
          setUri(resolved);
          setStatus(`Asset resolved: ${resolved}`);
        }
      })
      .catch((e) => {
        console.log('[docul] asset error:', e);
        if (mounted) setError(String(e));
      });
    return () => {
      mounted = false;
    };
  }, []);

  return (
    <View style={styles.container}>
      <Text style={styles.title}>docul example</Text>
      <Text style={styles.status}>{status}</Text>
      {error ? <Text style={styles.error}>{error}</Text> : null}
      {uri ? (
        <PdfView
          source={{ uri }}
          style={styles.pdf}
          onLoadComplete={(e) => {
            console.log('pages:', e.nativeEvent.numberOfPages);
            setStatus(`Loaded ${e.nativeEvent.numberOfPages} page(s)`);
          }}
          onError={(e) => {
            console.log('error:', e.nativeEvent);
            setError(`PDF Error [${e.nativeEvent.code}]: ${e.nativeEvent.message}`);
          }}
        />
      ) : null}
    </View>
  );
}

const styles = StyleSheet.create({
  container: { flex: 1, paddingTop: 48, backgroundColor: '#fff' },
  title: { fontSize: 18, fontWeight: '600', paddingHorizontal: 12 },
  status: { fontSize: 13, color: '#666', paddingHorizontal: 12, marginTop: 4 },
  error: { fontSize: 13, color: '#c00', paddingHorizontal: 12, marginTop: 4 },
  pdf: { flex: 1, margin: 12, backgroundColor: '#eee' },
});
