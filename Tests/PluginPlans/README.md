# Foundation, Framework, Debug ve PerfSentinel doğrulaması

[30 Aralık 2026 doğrulama kaydı](Verification.md) çevrimdışı kontrolleri ve motor denemelerini ayrı gösterir.

Foundation 1.16 için [merkezi olay doğrulaması](../../UnrealExtendedFoundation/Docs/MessageVerification.md) kanal envanterini, ayrı PIE komutunu, sandık zincirini ve Shipping kanıtını açıklar.

Python 3.9+ ve UE 5.6, 5.8 veya 5.9 kullan. Birleşik varlık raporu için Python 3.10+ gerekir. Her motor sürümünü ayrı bir dizinde çalıştır. Motorun yerel C++ araç zinciri kurulu olmalı.

## Kendi oyununu kullanmadan dene

Aşağıdaki komutları depo kökünden çalıştır. Örnek Windows yollarını motorun kurulumuna göre değiştir.

```sh
python Tests/PluginPlans/validate.py --engine-root "D:/UE_5.6" --trial-dir "D:/Trials/P56" --asset-report
python Tests/PluginPlans/validate.py --engine-root "D:/UE_5.8" --trial-dir "D:/Trials/P58" --asset-report
python Tests/PluginPlans/validate.py --engine-root "D:/UE_5.9" --trial-dir "D:/Trials/P59" --asset-report
```

`--trial-dir` depo dışında, henüz oluşturulmamış bir dizin bekler. [PlanTrial şablonu](Trial/PlanTrial.uproject) ile Foundation, Framework, Debug ve PerfSentinel eklentilerini oraya kopyalar. Kaynak ve test dizinleri kopyalandığı anda sabitlenir. Kod değiştiğinde yeni dizin seç. Bu seçenekle hedefleri ayrıca verme. `--dry-run` yalnızca komutları planlar.

Editor derlemesinden sonra [PlanTrialAssets](Trial/Source/PlanTrialEditor/PlanTrialAssetsCommandlet.cpp) üç boş harita ve bir yükleme profili üretir. Haritaların her birinde iki oyuncu başlangıç noktası bulunur. Kaynak depoda motor sürümüne bağlı ikili harita yoktur. Denetleyici bu dört temel varlığın da üretildiğini ve en az bir profilin hatasız olduğunu denetler. Haritalar ve test bağlayıcıları geliştirme içindir. Shipping paketine bu haritaları katma.

### Gerçek viewport ile oyun denemeleri

Grafik aygıtı ve kullanılabilir masaüstü varsa yeni bir deneme dizininde derleme, harita üretimi ve NullRHI kontrollerine oyun denemelerini de ekleyebilirsin.

```sh
python Tests/PluginPlans/validate.py --engine-root "D:/UE_5.8" --trial-dir "D:/Trials/Viewport58" --playtests --capture-inventory --asset-trace
```

`--playtests` altı ayrı oyun süreci açar. İlkinde kasıtlı kapı hatası, ikincisinde üç temiz deneme, kalanlarda dört envanter senaryosu doğrulanır. `--game-timeout` her süreç için saniye cinsinden sınırdır. Varsayılan değer 180'dir. İsteğe bağlı `--capture-inventory` yedinci süreçte `InventoryHarbor` senaryosunu PerfSentinel ile yeniden çalıştırır. İlk altı süreçte performans kaydı başlatılmaz. İz ve üst veri, oyunla aynı çalıştırma kimliğini taşımalıdır. Araç iz dosyasının boş olmadığını ve üst verinin eşleştiğini kontrol eder. İşaretlerin ve karelerin içeriğini aynı sürümün PerfSentinel editöründe analiz et.

Mevcut bir PlanTrial derlemesinde oyun denemelerini tek tek çalıştırmak için aşağıdaki PowerShell örneğini depo kökünden kullan.

```powershell
$game = @("--executable", "D:/UE_5.6/Engine/Binaries/Win64/UnrealEditor.exe",
          "--editor-project", "D:/Trials/P56/PlanTrial.uproject", "--saved", "D:/Trials/P56/Saved", "--timeout", "180")
$runner = "UnrealExtendedDebug/Scripts/run_playtest.py"
python $runner @game --depot-example --map L_DepotTest --scenario DepotDoor --inject-door-fault
if ($LASTEXITCODE -ne 1) { throw "Beklenen ikinci deneme hatası doğrulanamadı." }
python $runner @game --depot-example --map L_DepotTest --scenario DepotDoor
if ($LASTEXITCODE -ne 0) { throw "Depo testi başarısız." }
foreach ($scenario in "InventorySameMap", "InventoryHoldLifecycle", "InventoryMenu", "InventoryHarbor") {
    python $runner @game --inventory-example --map L_Menu --scenario $scenario
    if ($LASTEXITCODE -ne 0) { throw "$scenario başarısız." }
}
```

Aynı akışı 5.8 yollarıyla yinele. Paketli Development testi için üç haritayı cook listesine ekle, `--editor-project` seçeneğini kaldır ve oyunun çalıştırılabilir dosyasıyla gerçek Saved dizinini ver. [Kapı örneği](../../UnrealExtendedDebug/Docs/Playtests.md) bellekteki durumu kullanır. Hata eklenince ikinci denemede anahtar tükenir ama kapı açılmaz. CI aracı bu sapmayı, diğer denemeleri ve temizliği doğrular. Her sonuç `Saved/ExtendedDebug/Runs/<RunId>/result.json` altında saklanır.

[Envanter bağlayıcısı](Trial/Source/PlanTrial/PlanTrial.cpp) yalnızca Development veya Debug oyununda `-PlanInventory` seçeneğiyle devreye girer. İlk yükleme tamamlanınca çalışır. [Dört senaryo](../../UnrealExtendedDebug/Docs/Inspection.md#inventorysync-entegrasyonu) için oyun ayrı ayrı başlatılır. Etkin PerfSentinel kaydı varsa bekleme ve harita işaretlerini yazar. Tek bir çalıştırmayı kaydetmek için `python $runner @game --inventory-example --map L_Menu --scenario InventoryHarbor --capture` komutunu kullan. İz ve üst veri `Saved/PerfSentinel/<RunId>/` altında yer alır. Elle kayıt için önce `PerfSentinel.SetRunContext HarborRun041 standalone` komutunu ver. Ardından `PerfSentinel.StartCapture InventoryHarbor`, `Extended.Debug.Run InventoryHarbor HarborRun041` ve sonuçtan sonra `PerfSentinel.StopCapture` komutlarını çalıştır. Her yeni denemede farklı bir kimlik kullan. Senaryo dosyalarını yukarıdaki denemelerin ilk çalıştırması yerleştirir. Örnek haritalarda gerçek oyun yükü, ağ trafiği veya World Partition hücresi yoktur.

[Asset Inspector](../../UnrealExtendedFoundation/Docs/AssetManagement.md) ile takipli varlıkları kaydetmek için `validate.py --playtests` veya tek bir `run_playtest.py` komutuna `--asset-trace` ekle. Kapı örneğinde `asset-trace.json` boş olabilir. Envanter denemelerinde bu seçenek her beklemenin başında Foundation üzerinden motorun `DefaultTexture` dokusunu ister. `PlanInventory` grubunda her deneme ve adım için sırasıyla `Requested`, `Completed` (Ready) ve `Released` (Explicit) satırları zorunludur. Çalıştırma, oturum, istek, geçiş ve bırakılan tanıtıcı eşleşmelidir. `InventoryHoldLifecycle` iki farklı geçişte altı satır, diğerleri üçer satır üretir. Doku zaten bellekte olabilir. Bu süreler disk hızı ölçmez. Süreç geneli senkron yüklemeler için Inspector’dan iki ayrı JSON dışa aktar. Depo kökünden `python3 Tests/PluginPlans/asset_metrics.py baseline.json candidate.json` ile örnek sayısını, medyanı, p95’i, en kötü süreleri ve kapsam uyarılarını karşılaştır. Dört eklentili projeye ek olarak Gameplay ve SQL içeren projede pilot ve cook testlerini çalıştır.

[Gameplay Event Inspector](../../UnrealExtendedFoundation/Docs/GameplayEventInspector.md) için `validate.py --playtests` veya tek bir `run_playtest.py` komutuna `--gameplay-trace` ekle. `--capture-inventory` ile birlikte kullanırsan ayrı liman denemesinin performans kaydı ve oyun olayları aynı koşu kimliğini taşır. **Extended Framework → Foundation → Gameplay Event Inspector → Open trace** ile koşu dizinindeki `gameplay-trace.json` dosyasını aç. Kapı senaryosundaki bellek içi eylemler Playtest işaretleri üretir. Quest yönlendirmesini sınamak için Quest etkin bir projede `QuestPlugin.Actions.Trace` ve `QuestPlugin.Editor.ActionRoutes` testlerini de çalıştır.

### Liman izini çözümleme

Başarıyla biten `--capture` veya `--capture-inventory` çalıştırmasındaki `Run_…` kimliğini kullan. [Çözümleyici](analyze_inventory.py) önce oyun sonucunu ve izin kimliklerini karşılaştırır. Aynı motor sürümündeki `PerfSentinelAnalyze` komutunu ve deneme projesine kopyalanan Python çözümleyicisini çalıştırır. Çıkış için her seferinde yeni bir klasör ver. Envanter kaydı, oyun başladıktan sonra eklendiği için `LightweightBaseline` ve `-tracetailmb=0` ile sınırlanır. Varlıklarla ilişkilendirme için kayda `--asset-trace` ekle. Bu izi zorunlu tutmak için çözümleyiciye `--require-assets` ver.

```powershell
$run = "Run_0123456789abcdef0123456789abcdef" # Kendi çalıştırma kimliğini gir.
python -B Tests/PluginPlans/analyze_inventory.py --engine-root D:/UE_5.6 `
    --project D:/Trials/P56/PlanTrial.uproject --run-id $run --out "D:/Reports/$run"
if ($LASTEXITCODE -ne 0) { throw "Envanter izi doğrulanamadı." }
```

Paketli oyunda ayrıca `--saved` ile oyunun gerçek Saved dizinini belirt. `report/evidence.sqlite` içinde aynı oturum ve çalıştırma kimliğine ait ölçümler ile aşamalar aranır. Limanda harita yükleme ve hazır olma aşamaları aynı geçişe ait olmalı, aynı anda buluşmalı ve ikisi de `InventorySync` beklemesiyle örtüşmeli. `InventoryHoldLifecycle` için iki farklı geçiş beklenir. Yalnızca ikincisi zaman aşımına uğramalı. `--asset-trace` seçildiğinde her istek, o çalıştırmanın ilgili adımı ve `I1_A<deneme>_T<geçiş>` işaretiyle eşleştirilir. Çözümleyici istek, hazır olma ve bırakma kayıtlarını Foundation’ın `asset-trace.json` dosyasından okur. PerfSentinel yalnızca performans ve geçiş verilerini sağlar. İşaretler doğru olsa bile sıfır kareli bir aşamadan performans sonucu çıkarma.

### Win64 Development paketinde liman kaydı

Paketin `Windows/PlanTrial` dizinini ve bu paketi üreten deneme projesini kullan. UE 5.8.4'te D3D12 ile iz yazıldıktan sonra oyun 777003 ile kapandı. Bu [başarısız deneme](Verification.md#perfsentinel) sonrasında PerfSentinel artık kapanıştan önce izlemeyi durduruyor ve D3D12'de açtığı GPU iz kanalını kapatmadan önce bekleyen çizim komutlarını tamamlıyor. Düzeltmeyi yeni bir pakette önce `--dx12`, ardından ayrı bir çalıştırmada `--dx11` ile dene. Çalıştırıcı her iki durumda da temiz süreç çıkışı ve aynı oturumun `runtime_context.json` dosyasında istenen grafik API'sini arar. Projenin varsayılanını sınamak için iki seçeneği de kaldır.

```powershell
$package = "D:/Reports/Trial/Development/Windows/PlanTrial"
python -B UnrealExtendedDebug/Scripts/run_playtest.py --executable "$package/Binaries/Win64/PlanTrial.exe" `
    --saved "$package/Saved" --map L_Menu --inventory-example --scenario InventoryHarbor `
    --capture --gameplay-trace --asset-trace --dx12
if ($LASTEXITCODE -ne 0) { throw "Liman kaydı doğrulanamadı." }
```

Çalıştırıcının yazdığı `Run_...` kimliğini yukarıdaki `analyze_inventory.py` komutuna ver. Aynı komuta `--saved "$package/Saved"` ekle.

## Sandık denemesi

`--chest` seçeneği Win64 üzerinde yeni bir PlanTrial dizinine Quest, SQL, SQL Gameplay ve Save ekler.
İki oyuncunun PlayerState nesneleri aynı sunucu dünyasında oluşturulur. İki talep aynı sandık sürümünü
kullandığı için yalnızca birinin kabul edilmesi gerekir. Test, SQL oturumunu ödülden önce ve sonra
yeniden açar. Kazananın özel görevinin ilerlediğini, aynı anahtarla yeniden denendiğinde ikinci ödül
verilmediğini, çantada tek eşya kaldığını ve yerel kayıt ile Local sağlayıcısına yüklemenin tamamlandığını
denetler. Gerçek bulut hesabına bağlanmaz. Ayrı ağ istemcilerini veya işletim sistemi düzeyinde yeniden
başlatmayı sınamak için ayrıca çok oyunculu oyun testi gerekir.

```sh
python Tests/PluginPlans/validate.py --engine-root "D:/UE_5.6" --trial-dir "D:/Trials/Chest56" --chest
python Tests/PluginPlans/validate.py --engine-root "D:/UE_5.8" --trial-dir "D:/Trials/Chest58" --chest
```

**Gameplay Event Inspector → Open trace** ile deneme projesindeki `Saved/ChestTrial.json` dosyasını aç.
`playtest:ChestTrial step:1.2` aramasıyla kazananın ödül, envanter, kayıt ve bulut adımlarını bul.
`SQL.Result` satırlarında ilk işlem ve yinelenen yanıt ayrı görünür.

## Mevcut projede doğrulama

Mevcut C++ projesinde **UnrealExtendedFoundation**, **UnrealExtendedFramework**, **UnrealExtendedDebug** ve **UnrealExtendedPerfSentinel** etkin olmalı. Debug testleri için `bEnabled=true` gerekir. Araç proje tanımını ve ayarlarını düzenlemez. Unreal kendi olağan derleme çıktılarını ve geçici dosyalarını oluşturur.

Her motor sürümü için depo kökünden ayrı çalıştır. Aşağıdaki örnekte yolları ve iki hedef adını kendi projenle eşleştir.

```sh
python Tests/PluginPlans/validate.py --engine-root "D:/UE_5.6" --project "D:/Games/Demo/Demo.uproject" --editor-target DemoEditor --game-target Demo --output "D:/Reports/PluginPlans"
```

- `--dry-run` sürümü ve proje yolunu kontrol eder, komutları listeler. Başarı raporu üretmez.
- `--skip-build` mevcut editör derlemesini kullanır. Varsayılan akış önce Development Editor, Development Game ve Shipping Game hedeflerini ana platform için UBT ile derler. Editör derlemesi başarısızsa eski editörle test çalıştırmaz.
- `--build-timeout` ve `--editor-timeout` her işlem için saniye cinsinden sınır belirler. Varsayılanlar 3600 ve 1200 saniyedir.
- `--require-profiles` geçiş profilinin bulunmadığı projeyi hata sayar.

## Sonuçları okuma

Her çalıştırma ayrı bir `run-*` dizini oluşturur. `--output` verilmezse sistemin geçici dizinindeki `PluginPlans` kullanılır. `summary.json` motor sürümünü, hedefleri, komutları, süreleri, atlanan adımları ve günlük yollarını içerir. Her derlemenin UBT günlüğü aynı dizinde ayrı bir `*-ubt.txt` dosyasına yazılır. Farklı motor sürümleri böylece aynı `Log.txt` dosyasını taşımaya çalışmaz. Başarısızlıkta çıkış kodu sıfırdan farklıdır.

Editör `NullRHI` ile `ExtendedFoundation.Assets`, `ExtendedFoundation.Platform`, `ExtendedFoundation.GameplayTrace`, `UnrealExtendedFramework.LoadingScreen`, `UnrealExtendedDebug` ve `PerfSentinel` gruplarını çalıştırır. Araç her beklenen testin başarılı kaydını yeni `automation/index.json` içinde arar. Eksik, yarım kalmış, atlanmış veya başarısız test doğrulamayı durdurur. Ayrı `EFValidateTransitions` çalıştırmasında doğrulanan profil sayısı günlükten okunur.

**Elle doğrulanacaklar** arasında tek ve çift PIE, kesintisiz sunucu geçişi, seviye akışı ve World Partition, gerçek viewport ve MoviePlayer, bölünmüş ekranda odak ve ses, GPU ile ekran karşılaştırması, performans izleri ve ağ ölçümleri bulunur. Development ve Shipping için ayrıca paketle, oyunu aç ve Shipping’de Debug araçlarının kapalı kaldığını doğrula.

Sürücünün kendi çevrimdışı testlerini motor kurmadan `python -B -m unittest discover -s Tests/PluginPlans -v` ile çalıştırabilirsin. Geçici Python süreçleri motor ve UBT çıktılarını taklit eder.

## Girdi ve ses

[Kurulum ve test adımları](../../UnrealExtendedFramework/Docs/InputAndAudio.md) yerel oyuncu profillerini, miksleri, cihaz iznini ve fiziksel testleri kapsar. Otomasyon listesi artık [ayar sistemi](../../UnrealExtendedFramework/Docs/ModularSettings.md), girdi ve ses testlerini de içerir. Etkin çıkışı kesen `OutputRecovers` varsayılan listeye dahil edilmez.

- `--controls`, `EFValidateControls -AllSettings` ile Local, Player ve World tanımlarını, cihaz kurallarını, tuş eşlemelerini ve ses profilini denetler. Etiket ve seçenek metinlerini zorunlu tutmak için ayrıca `-run=EFValidateSettings -RequireLocalization` kullanabilirsin. `--require-controls` ayrıca kurulu ses profili ve Extended modifier bekler.
- Yeni bir `--trial-dir` ile `--controls`, `--require-controls` veya `--package-controls` seçersen dört temel varlığa ek olarak `/Game/Controls` altında `IA_Trial`, `IMC_Trial`, `DA_TrialSettings`, `DA_TrialAudio`, `SC_Trial` ve `Mix_Trial` oluşturulur. Denetleyici bu projede hem Extended modifier hem de ses profili arar.
- `--input-budget-us` ve `--audio-budget-us` hedef donanımın ölçümlerinden türetilen p95 sınırlarını uygular.
- `--package-controls` yeni bir `--trial-dir` ile Development ve Shipping arşivleri üretir. Her arşivde hedef platforma ve yapılandırmaya uygun oyun çalıştırılabilir dosyası ile `PlanTrial/Content/Controls` altındaki altı örnek varlık aranır. Kök başlatıcısı veya bir eklentideki aynı adlı dosya denetimi geçemez. Deneme projesinde fare ve gamepad için en az iki modifier kullanımı aranır. Geliştirme haritalarının (`L_DepotTest`, `L_Menu`, `L_Harbor`) üçü de Development paketinde bulunmalı. Shipping sürümünde yalnızca `/Engine/Maps/Entry` haritası seçilir. Üç test haritasından biri bile Shipping arşivinde görünürse denetim başarısız olur. Sürücü deneme projesinde IoStore ve Zen Store ayarlarını kapatır ve `UnrealPak -List` çıktısını okur. Mevcut projelerin ayarlarına dokunmaz. Gerçek oyun içeriğini ve IoStore paketlerini ayrıca test et.

### Win64 Shipping açılışı

[Denetleyici](check_shipping.py) yeni bir kullanıcı dizini açar ve yalnızca üretilen PlanTrial paketinin Win64 Shipping dosyasını çalıştırır. `--archive` ile doğrulama çalışmasının `Shipping` dizinini, `--output` ile henüz var olmayan bir dizini ver.

```powershell
python -B Tests/PluginPlans/check_shipping.py --archive D:/Reports/Trial/Shipping --output D:/Reports/Trial/ShippingCheck
if ($LASTEXITCODE -ne 0) { throw "Shipping açılışı doğrulanamadı." }
```

[PlanTrial](Trial/Source/PlanTrial/PlanTrial.cpp) yalnızca tek kullanımlık `-PlanTrialShippingCheck=<GUID>` ile açıldığında `Entry` dünyasında oyun başladıktan sonra yerel oyuncu ve pozitif boyutlu oyun görüntüsünü denetler. Sonucu çalıştırma kimliğine özel bir dosyaya yazar ve kapanır. Denetleyici aynı süreçte kapı ve envanter denemesinin seçeneklerini verir. Foundation varlık ölçümlerini de komut satırından açmayı dener. Yeni `Saved/ExtendedDebug`, `Saved/PerfSentinel` veya `Saved/Assets` dizinlerinde dosya oluşursa veya 120 saniyede süreç kapanmazsa deneme başarısız olur. Bu kontrol diğer oyunların, girdi kısayollarının veya ağ davranışının doğrulaması değildir.

## Foundation asset geçişi

Depo kökünden motor gerektirmeyen denetimleri çalıştır. Son komut her koşu için yeni bir çıktı dizini bekler.

```sh
python3 -B -m unittest discover -s Tests/PluginPlans
python3 -B Tests/PluginPlans/validate.py --asset-checks
python3 -B Tests/PluginPlans/asset_acceptance.py --output AssetEvidence
```

`validate.py --asset-checks --distribution <dizin>` çıkarılmış PerfSentinel dağıtımını da denetler. [CI](../../.github/workflows/extended-assets.yml) kaynak sınırını ve yükleme çağrılarını denetler, bağımsız Foundation betiklerinin çıktısını depodakiyle karşılaştırır. Örnek derleme `Menu-42` için artış 64 MiB, bilinmeyen sıkıştırılmış boyut sayısı 1 olmalıdır. Hedefli doğrulamalar için [test verileri](../../UnrealExtendedFoundation/Scripts/tests/fixtures) ve [eski rapor](Fixtures/PerfSentinelV4/README.md) kullanılır. Sonuçlar `Results.json`, `AssetReport.json` ve `AssetSummary.html` olarak saklanır. Ölçek ölçümünde Python hesaplarının tepe tahsisi kaydedilir.

UE 5.6 ve 5.8’de yeni birer PlanTrial projesiyle `--asset-report --package-controls` kullan. `--asset-report` aynı girdileri bağımsız betiklerle ve derlenmiş editörde `EFAssetAudit -Unified` ile işler. Raporlar farklıysa veya `AssetEvidence` çıktıları eksikse paketleme başlamaz. Paket denetimi, Foundation’ın envanter okuyucusuyla Development ve Shipping içeriklerini kontrol eder. Oyun arşivinde editöre ait analiz betiği bulunursa deneme başarısız olur.

Hazır bir editörde yalnızca rapor karşılaştırmasını çalıştırmak için aşağıdaki örneği kullan.

```sh
python Tests/PluginPlans/asset_acceptance.py --output D:/Trials/Evidence56 \
  --editor D:/UE_5.6/Engine/Binaries/Win64/UnrealEditor-Cmd.exe \
  --project D:/Trials/P56/PlanTrial.uproject
```

Yayın doğrulamasında Foundation’ı tek başına da derle. Asset Inspector’da üretilen JSON’u aç. `/Game/UI/T_Menu` için üç gelen bağlantıyı, döngüyü, iki ayrı oturumdaki aynı istek numarasını ve 64 MiB artışı kontrol et. PerfSentinel’i etkinleştirince [geçiş adımlarını](../../UnrealExtendedPerfSentinel/Docs/AssetMigration.md) gerçek iz ve Blueprint ile tekrarla. Geliştirme ve Shipping paketlerini [paketleme hattından](../../UnrealExtendedFoundation/Docs/AssetManagement.md) geçir. Eksik bir zorunlu paket yalnız tam dağıtımda hata üretmeli. Bir DLC listesinin okunamaması kapsam eksiği olmalı.

[Bütünleştirme sürücüsü](integration.py), Foundation varlık testlerinin tamamını, Gameplay montaj ve satranç testlerini ve SQL lease testini zorunlu tutar. Gameplay, SQL, Animation ve Meta kurulu ayrı bir test projesinde aşağıdaki grupları çalıştır.

- `UnrealExtendedGameplay.Assets` ve `UnrealExtendedGameplay.Placement.TrackedPreview`
- `UnrealExtendedSQL.Assets`, `UnrealExtendedSQL.Stress.Assets` ve `UnrealExtendedSQL.Editor.CookPackages`
- `UnrealExtendedAnimation.Motion.PageLifetimes` ve `UnrealExtendedMeta.Runtime.Catalog`

## Ortak olayların bütünleştirme testi

`integration.py prepare` komutu [envanterdeki](events.txt) 19 eklentiyi aynı deneme projesine kurar.
`PlanTrial.Messages.Catalog` çalışma anındaki kanalları `Config/PlanTrialChannels.txt` ile karşılaştırır.
Sahip modülü, yerel etiketi, veri tipini, yetki kuralını ve Analytics alanlarının yansıma bilgisini sınar.
[Motor adımları](../IntegratedVerification.md) için yeni bir proje oluştur. `filter` ve `check`
komutları eklenti geçiş testlerini de kapsar.

```sh
python -B Tests/PluginPlans/event_inventory.py --csv event-sites.csv
python -B -m unittest discover -s Tests/PluginPlans
```

Yeni kanallar için `--candidate` ile ayrı bir dosya oluştur. Sahip, veri tipi, izinli alanlar ve çağrı
yerlerindeki farkları inceledikten sonra envanteri güncelle. Yeni bir olay taşıyıcısı eklendiğinde
tarayıcıya o çağrı biçimi için de bir test ekle. Foundation 1.18 ile tarama kaynak filtreli
`RegisterListenerFrom` çağrılarını ve kalan yerel uyumluluk bağlantılarını (`compat:`) da kapsar.
`ExtendedFoundation.Messages.SourceRouting` iç içe yayını ve dinleyicinin ömrünü denetler.
`PlanTrial.Messages.NetworkPIE` aynı istemcideki iki cihaz dinleyicisinin birbirinden bağımsız
çalışmasını da sınar.

## Render çözünürlüğü

[Render Settings](../../UnrealExtendedFramework/Docs/RenderSettings.md) testleri, varsayılan otomasyon listesinde `UnrealExtendedFramework.Rendering` ve `UnrealExtendedFramework.ModularSettings.MonitorModes` altında çalışır. `--controls`, `--require-controls` ve `--package-controls` ile kurulan yeni PlanTrial projelerinde render modları etkinleştirilir. NullRHI testleri gerçek sahne boyutunu, sağlayıcı desteğini veya GPU maliyetini ölçmez. Bu kontrolleri Standalone Game ve hedef donanımda ayrıca çalıştır.
