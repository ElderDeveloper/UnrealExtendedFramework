# Modular Settings ile render çözünürlüğü

1920×1080 çıkışta 3840×2160 sahne çizmek için **Supersampling → SS200** seç. İki ekseni iki katına çıkarmak sahne piksel sayısını dört katına taşır. 3B görüntü çıkışa küçültülür. Pencere, monitör modu ve standart ekran arayüzü 1920×1080 kalır. Bu ayar GPU yükünü ve bellek kullanımını artırabilir.

## Hızlı kurulum

**Project Settings → Extended Framework → Extended Settings → Rendering** altında **Enable Render Settings** seçeneğini açıp oyun oturumunu yeniden başlat. Aynı ayarı projenin `DefaultGame.ini` dosyasına da yazabilirsin.

```ini
[/Script/UnrealExtendedFramework.EFModularProjectSettings]
bEnableRenderSettings=True
```

Alternatif olarak yerel ayar kapsayıcına **Extended Rendering Mode** ekle. Her iki yolda da eksik satırlar cihaz kurallarından ve kayıt yüklemesinden önce oluşturulur. Mevcut satırların varsayılanları ve kapsamları korunur. Otomatik eklenen satırlar cihaz ailesine kaydedilir. İlk etkinleştirmede mod Native olur. Özelliği açmayan projelerde eski yükseltici ve manuel ölçek akışı devam eder.

1920×1080 boyutunda tek oyunculu bir **Standalone Game** aç. Konsolda aşağıdaki komutları sırayla çalıştır.

```text
Settings.Render Preview 3840x2160 15
Settings.Render Status
```

İlk durum sorgusu ölçümü başlatır. Birkaç kare sonra `Settings.Render Status` komutunu tekrarla. Sonuçta **Output 1920x1080**, **estimated 3840x2160**, **r.ScreenPercentage 200** ve desteklenen görüntüleme yollarında **First view measured 3840x2160 -> 1920x1080** beklenir. Motorun piksel hizalaması küçük farklılıklar yaratabilir. Kabul etmek için süre dolmadan `Settings.Render Confirm`, geri dönmek için `Settings.Render Cancel` kullan. Ölçüm yoksa tahmini değeri gerçek çözünürlük olarak raporlama.

## Modlar ve menü satırları

| Mod | Ölçeği hangi ayar belirler? | Davranış |
| --- | --- | --- |
| `Native` | %100 | Dinamik çözünürlük ve seçilmiş harici yükseltici devreden çıkar. |
| `Custom` | `Settings.Graphics.Upscaler.ResolutionScale` | %25–200 arasında manuel ölçek. |
| `Supersampling` | `Settings.Graphics.Rendering.Supersampling` | Çıkışın en boy oranını koruyan sabit bir çarpan. |
| `Upscaling` | `Settings.Graphics.Upscaler` | TSR kendi ölçeğini, DLSS, FSR ve XeSS kendi kalite ayarlarını kullanır. Etkin bir yükseltici yoksa kayıtlı manuel ölçek kullanılır. |
| `Dynamic` | `Settings.Graphics.Rendering.TargetFPS` | Desteklenen platformlarda 30–240 FPS hedefinden kare bütçesi hesaplanır. Alt ve üst oranları projenin Dynamic Resolution ayarları belirler. Hedef FPS garantisi yoktur. |

Mod satırı `Settings.Graphics.Rendering.Mode` etiketidir. TSR giriş yüzdesini `Settings.Graphics.Rendering.TSRScale` üzerinden %25–100 arasında ayarla. Manuel modlarda `Settings.Display.AntiAliasingType` geçerlidir. Otomatik eklenen satırda Project seçeneği projenin ayarını kullanır. TSR yükseltme modu TSR yöntemini seçer. Donanım ve renderer desteği gerekir. DLSS seçiliyken Ray Reconstruction bağımsız bir seçenektir. Genel kalite önayarları yönetilen render ölçeğini değiştirmez.

| Seçenek | Eksen ölçeği | 1080p çıkış | 1440p çıkış |
| --- | ---: | ---: | ---: |
| Native | %100 | 1920×1080 | 2560×1440 |
| SS125 | %125 | 2400×1350 | 3200×1800 |
| SS133 | %133⅓ | 2560×1440 | 3413×1920 |
| SS150 | %150 | 2880×1620 | 3840×2160 |
| SS175 | %175 | 3360×1890 | 4480×2520 |
| SS200 | %200 | 3840×2160 | 5120×2880 |

Hedef piksel boyutları mevcut çıkışa göre **ölçeğe** çevrilir. Örneğin 1080p'de onaylanan SS200, ekran daha sonra 1440p olursa 5120×2880 hedefler. Ultrawide ekranlarda da çarpan iki eksene eşit uygulanır. 3440×1440 çıkışta 3840×2160 istemek en boy oranını değiştirir ve reddedilir. Bu durumda SS150 ile 5160×2160 kullanabilirsin.

## Blueprint ve UMG

[UEFRenderSettingsLibrary](../Source/UnrealExtendedFramework/ModularSettings/Rendering/EFRenderSettings.h) oyun dünyası üzerinden çalışır.

1. Hızlı seçim için **Preview Render Resolution** düğümüne hedef sahne boyutunu ver. Bilinen çarpanlardan biri tam uyuyorsa ilgili önayar seçilir. Diğer geçerli boyutlar Custom moduna çevrilir.
2. Birden çok alanı değiştirmek için **Get Render Request** sonucunda **Set Members in EF Render Request** kullan. Ardından **Preview Render Settings** çağır. Bu yöntem diğer alanlardaki proje tercihlerini korur.
3. Başarılı önizlemeden sonra **Get Render Status** üzerinden süreyi göster. **Confirm Render Preview** veya **Cancel Render Preview** ile bitir. Varsayılan süre 15 gerçek saniyedir ve 5–60 aralığına sınırlanır. Duraklatma geri sayımı durdurmaz.
4. `false` sonucunda işlemi başarılı gösterme. Pencere değişiminin veya sağlayıcı ayarının bitmesi gerekiyorsa süre içinde tekrar onaylanabilir. Kilitli değerler ve ilgili satırlarda bekleyen düzenlemeler önizlemeyi engeller. Onay öncesi diske yazılmaz. Genel ayar satırlarının doğrudan Apply işlemi bu önizleme akışını başlatmaz.

Hazır UMG davranışı için Widget Blueprint'in üst sınıfını [UEFRenderSettingsWidget](../Source/UnrealExtendedFramework/ModularSettings/UI/Rendering/EFRenderSettingsWidget.h) seç. Aşağıdaki adlarla istediğin kontrolleri tasarıma bağla. C++ sınıfı görsel düzeni projeye bırakır.

| Widget adı | Tür | İşlev |
| --- | --- | --- |
| RenderSize | ComboBoxString | Native ve izin verilen supersampling boyutları |
| PreviewButton | Button | Seçilen boyutu dener |
| ConfirmButton, CancelButton | Button | Bu widget'ın başlattığı önizlemeyi kabul eder veya iptal eder |
| StatusText, CountdownText | TextBlock | Çözünürlük, durum ve kalan süre |

**Fiziksel çözünürlük** için istek içindeki `DisplayResolution` ayrıca doldurulabilir. Sıfır değer pencereyi korur. Bu akış masaüstünde gerçek oyun penceresi, temiz bir **Extended Screen Resolution** satırı ve mevcut Windowed veya Fullscreen modu gerektirir. PIE ve Borderless kabul edilmez. Onay için yeni boyutun gerçekten viewport'a ulaşması gerekir. İptal veya zaman aşımı önceki boyuta dönüş ister.

## Render Inspector ve kabul testi

**Framework → Render Inspector** sekmesinden PIE oturumunu seç. İstenen ayarları, etkin modu, CVar değerini, tahmini sahne boyutunu ve son ölçümü karşılaştır. Konsol komutları ve editörün Screen Percentage geçersiz kılmaları sonucu değiştirebilir. Aynı süreçteki PIE oturumları konsol değişkenlerini ve GPU sağlayıcılarını paylaşır. Bağımsız karşılaştırmalarda ayrı oyun süreçleri kullan.

- Ölçüm, ilk 2B oyun görünümünün alan derinliği öncesi sahne rengi dikdörtgeni ile çıkış dikdörtgenini okur. Bölünmüş ekranda ölçüm tek bir oyuncuya aittir. Tam ekran tahmini tüm viewport'a aittir. VR, NullRHI veya ilgili post-process aşamasını çalıştırmayan yollar ölçüm vermeyebilir.
- Veri yalnızca talep üzerine, en fazla 10 Hz sıklıkta toplanır. Yarım saniyeyi geçen örnek gösterilmez. Öneri otomatik uygulanmaz. VRAM bilinmiyorsa veya 8 GiB altındaysa Native önerilir. 8, 12 ve 16 GiB eşiklerinde sırasıyla 2560×1440, 3200×1800 ve 3840×2160 piksel bütçesine sığan en büyük önayar önerilir. Gerçek maliyeti sahnende ölç.
- `Automation RunTests UnrealExtendedFramework.Rendering` ile hesap, öneri, mod, kayıt satırı ve inspector testlerini çalıştır. [PlanTrial](../../Tests/PluginPlans/README.md) bu testlerin raporda yer almasını denetler.
- Gerçek GPU'da 1080p ve 1440p'den 4K'ya geç. Süre aşımını, yeniden başlatma sonrası onaylanmış ölçeği, kalite menüsünü, pencere boyutu geri almayı ve desteklenen her yükselticiye gidiş dönüşü kontrol et. Dynamic modda kare bütçesini ve etkin çözünürlüğü farklı yüklerde incele. Development ve Shipping paketlerini ayrı ayrı çalıştır.
