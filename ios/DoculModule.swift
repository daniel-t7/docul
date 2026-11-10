import ExpoModulesCore
import UIKit

private struct DoculSource: Record {
  @Field var uri: String = ""
  @Field var headers: [String: String]? = nil
  @Field var password: String? = nil
}

public final class DoculModule: Module {
  public func definition() -> ModuleDefinition {
    Name("Docul")
    View(DoculPdfView.self) {
      Prop("source") { (view: DoculPdfView, source: DoculSource) in
        view.open(source: source)
      }
      Prop("maxZoom") { (view: DoculPdfView, value: Double?) in
        view.maxZoom = CGFloat(value ?? 5)
      }
      Events("onLoadComplete", "onPageChange", "onError")
    }
  }
}

public final class DoculPdfView: ExpoView, UIScrollViewDelegate {
  let scrollView = UIScrollView()
  let imageView = UIImageView()
  var maxZoom: CGFloat = 5
  var onLoadComplete = EventDispatcher()
  var onPageChange = EventDispatcher()
  var onError = EventDispatcher()

  required init(appContext: AppContext? = nil) {
    super.init(appContext: appContext)
    scrollView.delegate = self
    scrollView.minimumZoomScale = 1
    scrollView.maximumZoomScale = maxZoom
    scrollView.addSubview(imageView)
    addSubview(scrollView)
  }

  override public func layoutSubviews() {
    super.layoutSubviews()
    scrollView.frame = bounds
    imageView.frame = scrollView.bounds
  }

  func open(source: DoculSource) {
    guard let url = URL(string: source.uri) else {
      onError(["code": 102, "message": "source URI is invalid"])
      return
    }
    URLSession.shared.dataTask(with: url) { [weak self] data, _, error in
      guard let self else { return }
      if let error {
        DispatchQueue.main.async {
          self.onError(["code": 2, "message": error.localizedDescription])
        }
        return
      }
      guard let data, let image = UIImage(data: data) else {
        DispatchQueue.main.async {
          self.onError(["code": 3, "message": "document could not be loaded"])
        }
        return
      }
      DispatchQueue.main.async {
        self.imageView.image = image
        self.imageView.sizeToFit()
        self.scrollView.contentSize = self.imageView.bounds.size
        self.onLoadComplete(["numberOfPages": 1])
        self.onPageChange(["page": 0])
      }
    }.resume()
  }

  public func viewForZooming(in scrollView: UIScrollView) -> UIView? {
    imageView
  }
}
