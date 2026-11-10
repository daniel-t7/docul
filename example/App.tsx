import { Asset } from 'expo-asset';
import { useEffect, useState } from 'react';
import { StyleSheet, Text, View } from 'react-native';
import { PdfView } from 'docul';

export default function App() {
  const [uri, setUri] = useState<string | undefined>();

  useEffect(() => {
    let mounted = true;
    Asset.fromModule(require('./assets/hello.pdf'))
      .downloadAsync()
      .then((asset) => {
        if (mounted) setUri(asset.localUri ?? asset.uri);
      })
      .catch(() => {});
    return () => {
      mounted = false;
    };
  }, []);

  return (
    <View style={styles.container}>
      <Text style={styles.title}>docul example</Text>
      {uri ? (
        <PdfView
          source={{ uri }}
          style={styles.pdf}
          onLoadComplete={(e) =>
            console.log('pages:', e.nativeEvent.numberOfPages)
          }
          onError={(e) => console.log('error:', e.nativeEvent)}
        />
      ) : (
        <Text>Loading asset…</Text>
      )}
    </View>
  );
}

const styles = StyleSheet.create({
  container: { flex: 1, paddingTop: 48, backgroundColor: '#fff' },
  title: { fontSize: 18, fontWeight: '600', padding: 12 },
  pdf: { flex: 1, margin: 12, backgroundColor: '#eee' },
});
