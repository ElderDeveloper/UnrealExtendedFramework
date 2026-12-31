# Üç eklentiyi bir Unreal projesinde doğrulama

Python 3.9+ ve UE 5.6 veya 5.8 kullan. Her motor sürümünü ayrı bir dizinde çalıştır. Motorun yerel C++ araç zinciri kurulu olmalı.

## Kendi oyununu kullanmadan dene

Aşağıdaki komutları depo kökünden çalıştır. Örnek Windows yollarını motorun kurulumuna göre değiştir.

```sh
python Tests/PluginPlans/validate.py --engine-root "D:/UE_5.6" --trial-dir "D:/Trials/P56"
python Tests/PluginPlans/validate.py --engine-root "D:/UE_5.8" --trial-dir "D:/Trials/P58"
```

`--trial-dir` depo dışında, henüz oluşturulmamış bir dizin bekler. [PlanTrial şablonu](Trial/PlanTrial.uproject) ile Foundation, Framework, Debug ve PerfSentinel eklentilerini oraya kopyalar. Kaynak ve test dizinleri kopyalandığı anda sabitlenir. Kod değiştiğinde yeni dizin seç. Bu seçenekle hedefleri ayrıca verme. `--dry-run` yalnızca komutları planlar.

Editor derlemesinden sonra [PlanTrialAssets](Trial/Source/PlanTrialEditor/PlanTrialAssetsCommandlet.cpp) üç boş harita ve bir yükleme profili üretir. Haritaların her birinde iki oyuncu başlangıç noktası bulunur. Kaynak depoda motor sürümüne bağlı ikili harita yoktur. Denetleyici dört yeni varlığın da üretildiğini ve en az bir profilin hatasız olduğunu denetler. Haritalar ve test bağlayıcıları geliştirme içindir. Shipping paketine bu haritaları katma.

### Gerçek viewport ile oyun denemeleri

Grafik aygıtı ve kullanılabilir masaüstü varsa yeni bir deneme dizininde derleme, harita üretimi ve NullRHI kontrollerine oyun denemelerini de ekleyebilirsin.

```sh
python Tests/PluginPlans/validate.py --engine-root "D:/UE_5.8" --trial-dir "D:/Trials/Viewport58" --playtests --capture-inventory
```

`--playtests` beş ayrı oyun süreci açar. İlkinde kasıtlı kapı hatası, ikincisinde üç temiz deneme, kalanlarda üç envanter senaryosu doğrulanır. `--game-timeout` her süreç için saniye cinsinden sınırdır. Varsayılan değer 180'dir. İsteğe bağlı `--capture-inventory` altıncı süreçte `InventoryHarbor` senaryosunu PerfSentinel ile yeniden çalıştırır. İlk beş süreçte performans kaydı başlatılmaz. İz ve üst veri, oyunla aynı çalıştırma kimliğini taşımalıdır. Araç iz dosyasının boş olmadığını ve üst verinin eşleştiğini kontrol eder. İşaretlerin ve karelerin içeriğini aynı sürümün PerfSentinel editöründe analiz et.

Mevcut bir PlanTrial derlemesinde oyun denemelerini tek tek çalıştırmak için aşağıdaki PowerShell örneğini depo kökünden kullan.

```powershell
$game = @("--executable", "D:/UE_5.6/Engine/Binaries/Win64/UnrealEditor.exe",
          "--editor-project", "D:/Trials/P56/PlanTrial.uproject", "--saved", "D:/Trials/P56/Saved", "--timeout", "180")
$runner = "UnrealExtendedDebug/Scripts/run_playtest.py"
python $runner @game --depot-example --map L_DepotTest --scenario DepotDoor --inject-door-fault
if ($LASTEXITCODE -ne 1) { throw "Beklenen ikinci deneme hatası doğrulanamadı." }
python $runner @game --depot-example --map L_DepotTest --scenario DepotDoor
if ($LASTEXITCODE -ne 0) { throw "Depo testi başarısız." }
foreach ($scenario in "InventorySameMap", "InventoryMenu", "InventoryHarbor") {
    python $runner @game --inventory-example --map L_Menu --scenario $scenario
    if ($LASTEXITCODE -ne 0) { throw "$scenario başarısız." }
}
```

Aynı akışı 5.8 yollarıyla yinele. Paketli Development testi için üç haritayı cook listesine ekle, `--editor-project` seçeneğini kaldır ve oyunun çalıştırılabilir dosyasıyla gerçek Saved dizinini ver. [Kapı örneği](../../UnrealExtendedDebug/Docs/Playtests.md) bellekteki durumu kullanır. Hata eklenince ikinci denemede anahtar tükenir ama kapı açılmaz. CI aracı bu sapmayı, diğer denemeleri ve temizliği doğrular. Her sonuç `Saved/ExtendedDebug/Runs/<RunId>/result.json` altında saklanır.

[Envanter bağlayıcısı](Trial/Source/PlanTrial/PlanTrial.cpp) yalnızca Development veya Debug oyununda `-PlanInventory` seçeneğiyle devreye girer. İlk yükleme tamamlanınca çalışır. [Üç senaryo](../../UnrealExtendedDebug/Docs/Inspection.md#inventorysync-entegrasyonu) için oyun ayrı ayrı başlatılır. Etkin PerfSentinel kaydı varsa bekleme ve harita işaretlerini yazar. Tek bir çalıştırmayı kaydetmek için `python $runner @game --inventory-example --map L_Menu --scenario InventoryHarbor --capture` komutunu kullan. İz ve üst veri `Saved/PerfSentinel/<RunId>/` altında yer alır. Elle kayıt için önce `PerfSentinel.SetRunContext HarborRun041 standalone` komutunu ver. Ardından `PerfSentinel.StartCapture InventoryHarbor`, `Extended.Debug.Run InventoryHarbor HarborRun041` ve sonuçtan sonra `PerfSentinel.StopCapture` komutlarını çalıştır. Her yeni denemede farklı bir kimlik kullan. Senaryo dosyalarını yukarıdaki denemelerin ilk çalıştırması yerleştirir. Örnek haritalarda gerçek oyun yükü, ağ trafiği veya World Partition hücresi yoktur.

[Asset Inspector](../../UnrealExtendedFoundation/Docs/AssetManagement.md) ile takipli varlıkları kaydetmek için `validate.py --playtests` veya tek bir `run_playtest.py` komutuna `--asset-trace` ekle. Senaryo takipli istek üretmiyorsa geçerli bir `asset-trace.json` boş olabilir. Süreç geneli senkron yüklemeler için Inspector’dan iki ayrı JSON dışa aktar. Depo kökünden `python3 Tests/PluginPlans/asset_metrics.py baseline.json candidate.json` ile örnek sayısını, medyanı, p95’i, en kötü süreleri ve kapsam uyarılarını karşılaştır. Dört eklentili projeye ek olarak Gameplay ve SQL içeren projede pilot ve cook testlerini çalıştır.

[Gameplay Event Inspector](../../UnrealExtendedFoundation/Docs/GameplayEventInspector.md) için `validate.py --playtests` veya tek bir `run_playtest.py` komutuna `--gameplay-trace` ekle. `--capture-inventory` ile birlikte kullanırsan ayrı liman denemesinin performans kaydı ve oyun olayları aynı koşu kimliğini taşır. **Extended Framework → Foundation → Gameplay Event Inspector → Open trace** ile koşu dizinindeki `gameplay-trace.json` dosyasını aç. Kapı senaryosundaki bellek içi eylemler Playtest işaretleri üretir. Quest yönlendirmesini sınamak için Quest etkin bir projede `QuestPlugin.Actions.Trace` ve `QuestPlugin.Editor.ActionRoutes` testlerini de çalıştır.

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

Her çalıştırma ayrı bir `run-*` dizini oluşturur. `--output` verilmezse sistemin geçici dizinindeki `PluginPlans` kullanılır. `summary.json` motor sürümünü, hedefleri, komutları, süreleri, atlanan adımları ve günlük yollarını içerir. Başarısızlıkta çıkış kodu sıfırdan farklıdır.

Editör `NullRHI` ile `ExtendedFoundation.GameplayTrace`, `UnrealExtendedFramework.LoadingScreen`, `UnrealExtendedDebug` ve `PerfSentinel` gruplarını çalıştırır. Araç her beklenen testin başarılı kaydını yeni `automation/index.json` içinde arar. Eksik, yarım kalmış, atlanmış veya başarısız test doğrulamayı durdurur. Ayrı `EFValidateTransitions` çalıştırmasında doğrulanan profil sayısı günlükten okunur.

**Elle doğrulanacaklar** arasında tek ve çift PIE, kesintisiz sunucu geçişi, seviye akışı ve World Partition, gerçek viewport ve MoviePlayer, bölünmüş ekranda odak ve ses, GPU ile ekran karşılaştırması, performans izleri ve ağ ölçümleri bulunur. Development ve Shipping için ayrıca paketle, oyunu aç ve Shipping’de Debug araçlarının kapalı kaldığını doğrula.

Sürücünün kendi çevrimdışı testlerini motor kurmadan `python -B -m unittest discover -s Tests/PluginPlans -v` ile çalıştırabilirsin. Geçici Python süreçleri motor ve UBT çıktılarını taklit eder.

## Girdi ve ses

[Kurulum ve test adımları](../../UnrealExtendedFramework/Docs/InputAndAudio.md) yerel oyuncu profillerini, miksleri, cihaz iznini ve fiziksel testleri kapsar. Otomasyon listesi artık girdi ve ses testlerini de içerir. Etkin çıkışı kesen `OutputRecovers` varsayılan listeye dahil edilmez.

- `--controls` ayar ve eşleme denetimini çalıştırır. `--require-controls` ayrıca kurulu ses profili ve Extended modifier bekler.
- `--input-budget-us` ve `--audio-budget-us` hedef donanımın ölçümlerinden türetilen p95 sınırlarını uygular.
- `--package-controls` yeni bir `--trial-dir` ile Development ve Shipping arşivleri üretir. Pakette oyun dosyası ve içerik aranır. Deneme projesi kendi oyun varlıklarını içermez.

## Foundation asset geçişi

Depo kökünden motor gerektirmeyen denetimleri çalıştır. Son komut her koşu için yeni bir çıktı dizini bekler.

```sh
python3 -B -m unittest discover -s Tests/PluginPlans
python3 -B Tests/PluginPlans/validate.py --asset-checks
python3 -B Tests/PluginPlans/asset_acceptance.py --output AssetEvidence
```

`validate.py --asset-checks --distribution <dizin>` çıkarılmış PerfSentinel dağıtımını da denetler. [CI](../../.github/workflows/extended-assets.yml) kaynak sınırını ve yükleme çağrılarını denetler, bağımsız Foundation betiklerinin çıktısını depodakiyle karşılaştırır. Örnek derleme `Menu-42` için artış 64 MiB, bilinmeyen sıkıştırılmış boyut sayısı 1 olmalıdır. Hedefli doğrulamalar için [test verileri](../../UnrealExtendedFoundation/Scripts/tests/fixtures) ve [eski rapor](Fixtures/PerfSentinelV4/README.md) kullanılır. Sonuçlar `Results.json`, `AssetReport.json` ve `AssetSummary.html` olarak saklanır. Ölçek ölçümünde Python hesaplarının tepe tahsisi kaydedilir.

UE 5.6 ve 5.8’de yeni birer PlanTrial projesiyle yukarıdaki derleme akışını `--package-controls` kullanarak çalıştır. Derlenmiş her editörde aynı girdileri gerçek commandlet ile karşılaştırmak için örneği motor ve proje yollarına uyarla.

```sh
python Tests/PluginPlans/asset_acceptance.py --output D:/Trials/Evidence56 \
  --editor D:/UE_5.6/Engine/Binaries/Win64/UnrealEditor-Cmd.exe \
  --project D:/Trials/P56/PlanTrial.uproject
```

Yayın doğrulamasında Foundation’ı tek başına da derle. Asset Inspector’da üretilen JSON’u aç. `/Game/UI/T_Menu` için üç gelen bağlantıyı, döngüyü, iki ayrı oturumdaki aynı istek numarasını ve 64 MiB artışı kontrol et. PerfSentinel’i etkinleştirince [geçiş adımlarını](../../UnrealExtendedPerfSentinel/Docs/AssetMigration.md) gerçek iz ve Blueprint ile tekrarla. Geliştirme ve Shipping paketlerini [paketleme hattından](../../UnrealExtendedFoundation/Docs/AssetManagement.md) geçir. Eksik bir zorunlu paket yalnız tam dağıtımda hata üretmeli. Bir DLC listesinin okunamaması kapsam eksiği olmalı.

Gameplay, SQL, Animation ve Meta kurulu bir test projesinde ek olarak aşağıdaki grupları çalıştır.

- `UnrealExtendedGameplay.Assets` ve `UnrealExtendedGameplay.Placement.TrackedPreview`
- `UnrealExtendedSQL.Assets`, `UnrealExtendedSQL.Stress.Assets` ve `UnrealExtendedSQL.Editor.CookPackages`
- `UnrealExtendedAnimation.Motion.PageLifetimes` ve `UnrealExtendedMeta.Runtime.Catalog`
