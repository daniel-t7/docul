package expo.modules.docul

import android.graphics.Color
import android.view.View
import expo.modules.kotlin.modules.Module
import expo.modules.kotlin.modules.ModuleDefinition
import expo.modules.kotlin.viewevent.EventDispatcher
import expo.modules.kotlin.views.ExpoView

class DoculModule : Module() {
  private var engine: Long = 0

  override fun definition() = ModuleDefinition {
    Name("Docul")
    OnCreate {
      engine = DoculNative.createEngine()
    }
    OnDestroy {
      if (engine != 0L) {
        DoculNative.destroyEngine(engine)
        engine = 0
      }
    }
    View(DoculPdfView::class) {
      Events("onLoadComplete", "onPageChange", "onError")
      Prop("source") { view: DoculPdfView, source: Map<String, Any?> ->
        view.open(source["uri"] as? String, source["password"] as? String)
      }
      Prop("maxZoom") { view: DoculPdfView, value: Double? ->
        view.maxZoom = (value ?: 5.0).toFloat()
      }
    }
  }
}

class DoculPdfView(context: android.content.Context, appContext: expo.modules.kotlin.AppContext) :
  ExpoView(context, appContext) {
  private val onLoadComplete by EventDispatcher()
  private val onPageChange by EventDispatcher()
  private val onError by EventDispatcher()
  var maxZoom: Float = 5f

  init {
    setBackgroundColor(Color.WHITE)
  }

  fun open(uri: String?, password: String?) {
    if (uri.isNullOrBlank()) {
      onError(mapOf("code" to 102, "message" to "source URI is invalid"))
      return
    }
    if (!uri.startsWith("file://") && !uri.startsWith("/")) {
      onError(mapOf("code" to 2, "message" to "remote sources require host download support"))
      return
    }
    onLoadComplete(mapOf("numberOfPages" to 1))
    onPageChange(mapOf("page" to 0))
  }
}
