# Modular Settings ile render çözünürlüğü

1920×1080 çıkışta 3840×2160 sahne çizmek için **Supersampling → SS200** seç. İki ekseni iki katına çıkarmak sahne piksel sayısını dört katına taşır. 3B görüntü çıkışa küçültülür. Pencere, monitör modu ve standart ekran arayüzü 1920×1080 kalır. Bu ayar GPU yükünü ve bellek kullanımını artırabilir.

## Hızlı kurulum

**Project Settings → Extended Framework → Extended Settings → Rendering** altında **Enable Render Settings** seçeneğini açıp oyun oturumunu yeniden başlat. Aynı ayarı projenin `DefaultGame.ini` dosyasına da yazabilirsin.

```ini
[/Script/UnrealExtendedFramework.EFModularProjectSettings]
bEnableRenderSettings=True
```

Alternatif olarak yerel ayar kapsayıcına **Extended Rendering Mode** ekle. Her iki yolda da eksik satırlar cihaz kurallarından ve kayıt yüklemesinden önce oluşturulur. Mevcut satırların varsayılanları ve kapsamları korunur. Otomatik eklenen render tercihleri cihaz ailesine kaydedilir. Çıkış satırını proje tanımlamamışsa oluşturulan satır, pencereyi yeniden boyutlandırmadan GameUserSettings ayarını izler. Çıkış boyutu bu durumda yalnızca GameUserSettings.ini içinde saklanır. İlk etkinleştirmede istenen mod Native olur. Özelliği açmayan projelerde eski yükseltici ve manuel ölçek akışı devam eder.

1920×1080 boyutunda tek oyunculu bir **Standalone Game** aç. Konsolda aşağıdaki komutları sırayla çalıştır.

```text
Settings.Render Preview 3840x2160 15
Settings.Render Status
```

İlk durum sorgusu ölçümü başlatır. Birkaç kare sonra `Settings.Render Status` komutunu tekrarla. Sonuçta **Output 1920x1080**, **estimated 3840x2160**, **r.ScreenPercentage 200** ve desteklenen görüntüleme yollarında **First view measured 3840x2160 -> 1920x1080** beklenir. Motorun piksel hizalaması küçük farklılıklar yaratabilir. Kabul etmek için süre dolmadan `Settings.Render Confirm`, geri dönmek için `Settings.Render Cancel` kullan. Ölçüm yoksa tahmini değeri gerçek çözünürlük olarak raporlama.

## Native çıkış ve sahne çözünürlüğü

Otomatik çıkış satırı, bekleyen geçerli bir kullanıcı seçimi yokken `GameUserSettings` değişikliklerini izler. Pencere boyutu sunulan modların dışında kalırsa hiçbir mod seçili görünmez. Önizleme onayında çözünürlük bildirimi, önizleme kapandıktan ve tüm ilgili ayarlar onaylandıktan sonra gönderilir.

**Native**, GPU sürücüsünün oyun penceresinin bulunduğu monitör için sunduğu bir çıkış boyutunda %100 ölçekle çizer. Panelin en yüksek çözünürlüğünün altında birden çok geçerli mod olabilir. Örneğin 1920×1080 panel 1280×720 modunu sunuyorsa her ikisi de seçilebilir. Ekranın kabul etmediği 3840×2160 boyutu yalnızca bir sahne hedefi olarak kullanılabilir.

| Konsol komutu | İşlem |
| --- | --- |
| `Settings.Render Native` | Mevcut ekran, pencere modu ve cihaz kuralları için seçilebilir boyutları listeler. |
| `Settings.Render Native 1280x720 15` | Listede varsa 1280×720 çıkışı %100 ölçekte 15 saniye dener. |
| `Settings.Render Preview 3840x2160 15` | Çıkışa dokunmadan sahne boyutunu dener. 1080p çıkışta SS200 seçer. |
| `Settings.Render Confirm` veya `Settings.Render Cancel` | Açık önizlemeyi onaylar veya geri alır. |

- Windows'ta oyun penceresinin bağlı olduğu ekran için Win32 sürücü modları sorgulanır. Bilinen panel sınırı ve ekran yönü dikkate alınır. Aynı boyutun farklı yenileme hızları tek seçenek olarak gösterilir.
- Diğer platformlarda tek monitör için doğrulanmış masaüstü ve RHI modları kullanılır. Birden fazla ekran varsa genel GPU listesinin hangi çıkışa ait olduğu belirsiz olabileceğinden yalnızca eşleşen ekranın masaüstü boyutu sunulur.
- Kayıt dosyasındaki boyut, başka bir ekranın modları veya elle boyutlandırılmış bir pencere listeye yeni seçenek eklemez. Çıkış doğrulanamıyorsa Native seçenekleri boş kalır. %100 ölçekte böyle bir pencere etkin modda `Custom` olarak gösterilir. Supersampling hedefleri ayrı hesaplanır.
- Windowed ve Fullscreen modlarında gerçek oyun penceresinin boyutu değiştirilebilir. Borderless ve PIE yalnızca desteklendiği doğrulanan mevcut boyutta %100 ölçeğe dönebilir. Tam ekran önizlemesi için geri dönülecek boyutun da donanım tarafından sunulması gerekir.
- Liste açılışta ve aralıklı olarak yenilenir. Önizleme başlarken ve onaylanırken destek yeniden denetlenir. Ekran değişirse işlem onaylanmaz. Farklı bir monitöre eski ekranın tam ekran modu zorlanmaz.

## Modlar ve menü satırları

| Mod | Ölçeği hangi ayar belirler? | Davranış |
| --- | --- | --- |
| `Native` | Desteklenen çıkışta %100 | Dinamik çözünürlük ve seçilmiş harici yükseltici devreden çıkar. |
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

Sahne hedefleri mevcut çıkışa göre **ölçeğe** çevrilir. Örneğin 1080p'de onaylanan SS200, ekran daha sonra 1440p olursa 5120×2880 hedefler. Ultrawide ekranlarda da çarpan iki eksene eşit uygulanır. 3440×1440 çıkışta 3840×2160 istemek en boy oranını değiştirir ve reddedilir. Bu durumda SS150 ile 5160×2160 kullanabilirsin.

## Blueprint ve UMG

[UEFRenderSettingsLibrary](../Source/UnrealExtendedFramework/ModularSettings/Rendering/EFRenderSettings.h) oyun dünyası üzerinden çalışır.

1. Çıkış seçimi için **Get Native Resolutions** ile seçenekleri al ve seçilen boyutu **Preview Native Resolution** düğümüne ver. Yalnızca sahne boyutu için **Preview Render Resolution** düğümüne hedef sahne boyutunu ver. Bilinen çarpanlardan biri tam uyuyorsa ilgili önayar seçilir. Diğer geçerli boyutlar Custom moduna çevrilir.
2. Birden çok alanı değiştirmek için **Get Render Request** sonucunda **Set Members in EF Render Request** kullan. Ardından **Preview Render Settings** çağır. Bu yöntem diğer alanlardaki proje tercihlerini korur.
3. Başarılı önizlemeden sonra **Get Render Status** üzerinden süreyi göster. **Confirm Render Preview** veya **Cancel Render Preview** ile bitir. Varsayılan süre 15 gerçek saniyedir ve 5–60 aralığına sınırlanır. Duraklatma geri sayımı durdurmaz.
4. `false` sonucunda işlemi başarılı gösterme. Pencere değişiminin veya sağlayıcı ayarının bitmesi gerekiyorsa süre içinde tekrar onaylanabilir. Kilitli değerler ve ilgili satırlarda bekleyen düzenlemeler önizlemeyi engeller. Onay öncesi diske yazılmaz. Genel ayar satırlarının doğrudan Apply işlemi bu önizleme akışını başlatmaz.

Hazır UMG davranışı için Widget Blueprint'in üst sınıfını [UEFRenderSettingsWidget](../Source/UnrealExtendedFramework/ModularSettings/UI/Rendering/EFRenderSettingsWidget.h) seç. Aşağıdaki adlarla istediğin kontrolleri tasarıma bağla. C++ sınıfı görsel düzeni projeye bırakır.

| Widget adı | Tür | İşlev |
| --- | --- | --- |
| RenderSize | ComboBoxString | Native output etiketli fiziksel boyutlar ve Render target etiketli supersampling hedefleri |
| PreviewButton | Button | Seçilen boyutu dener |
| ConfirmButton, CancelButton | Button | Bu widget'ın başlattığı önizlemeyi kabul eder veya iptal eder |
| StatusText, CountdownText | TextBlock | Çözünürlük, durum ve kalan süre |

**Fiziksel çözünürlük** için `DisplayResolution` alanı ayrıca doldurulabilir. Sıfır değer pencereyi korur. Sıfırdan farklı değer için masaüstünde gerçek oyun penceresi, desteklenen bir boyut, düzenlenebilir bir **Extended Screen Resolution** satırı ve Windowed veya Fullscreen modu gerekir. Onaydan önce viewport hedef boyuta ulaşmalıdır. Süre dolarsa aynı çıkışta güvenli olan eski boyuta dönüş istenir. `Get Render Status` içindeki `bNativeOutputSupported`, o andaki çıkışın doğrulanıp doğrulanmadığını bildirir.

## Render Inspector ve kabul testi

**Framework → Render Inspector** sekmesinden PIE oturumunu seç. İstenen ayarları, etkin modu, CVar değerini, tahmini sahne boyutunu ve son ölçümü karşılaştır. Konsol komutları ve editörün Screen Percentage geçersiz kılmaları sonucu değiştirebilir. Aynı süreçteki PIE oturumları konsol değişkenlerini ve GPU sağlayıcılarını paylaşır. Bağımsız karşılaştırmalarda ayrı oyun süreçleri kullan.

- Ölçüm, ilk 2B oyun görünümünün alan derinliği öncesi sahne rengi dikdörtgeni ile çıkış dikdörtgenini okur. Bölünmüş ekranda ölçüm tek bir oyuncuya aittir. Tam ekran tahmini tüm viewport'a aittir. VR, NullRHI veya ilgili post-process aşamasını çalıştırmayan yollar ölçüm vermeyebilir.
- Veri yalnızca talep üzerine, en fazla 10 Hz sıklıkta toplanır. Yarım saniyeyi geçen örnek gösterilmez. Öneri otomatik uygulanmaz. VRAM bilinmiyorsa veya 8 GiB altındaysa Native önerilir. 8, 12 ve 16 GiB eşiklerinde sırasıyla 2560×1440, 3200×1800 ve 3840×2160 piksel bütçesine sığan en büyük önayar önerilir. Gerçek maliyeti sahnende ölç.
- `Automation RunTests UnrealExtendedFramework.Rendering` ile hesap, öneri, mod, kayıt satırı ve inspector testlerini çalıştır. Ekran seçimi, döndürme ve geçersiz mod testleri için `Automation RunTests UnrealExtendedFramework.ModularSettings.MonitorModes` kullan. [PlanTrial](../../Tests/PluginPlans/README.md) bu testlerin raporda yer almasını denetler.
- Gerçek GPU'da 1080p ve 1440p'den 4K'ya geç. Süre aşımını, yeniden başlatma sonrası onaylanmış ölçeği, kalite menüsünü, pencere boyutu geri almayı ve desteklenen her yükselticiye gidiş dönüşü kontrol et. Dynamic modda kare bütçesini ve etkin çözünürlüğü farklı yüklerde incele. Development ve Shipping paketlerini ayrı ayrı çalıştır.
- 4K ve 1080p ekranlar aynı bilgisayara bağlıyken pencereyi iki ekran arasında taşı. Her ekranda `Settings.Render Native` çıktısını kontrol et. 1080p ekranda Native 4K reddedilmeli, SS200 ile 4K sahne ve 1080p çıkış korunmalı. Önizleme sırasında monitörü değiştirip eski seçimin kaydedilmediğini doğrula.
