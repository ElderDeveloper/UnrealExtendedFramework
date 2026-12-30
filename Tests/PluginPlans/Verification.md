# PlanTrial doğrulama kaydı

30 Aralık 2026, Windows 11 x64. Bu deneme `789c6a32` tabanlı çalışma ağacında, her motor sürümü için ayrı bir PlanTrial projesiyle yürütüldü. Projenin haritaları boş. Buradaki sonuçlar gerçek oyun yükünü, ağ trafiğini veya cihaz uyumluluğunu ölçmez.

## Çevrimdışı kontroller

Python 3.13.3 ile depo kökünden çalıştırıldı. Windows'ta geçici dizinin yolu boşluk içerebilir. `Build.bat` tarafından yorumlanan `!` ve `%` gibi karakterler içermemeli.

| Test | Sonuç | Doğrulanan davranış |
|---|---:|---|
| [PlanTrial sürücüsü](test_validate.py), [varlık ölçümleri](test_asset_metrics.py), [envanter izi](test_analyze_inventory.py), [Shipping](test_check_shipping.py) ve [bütünleştirme](test_integration.py) | 36/36 | Sahte motor süreçleriyle eksik veya yinelenen test, hatalı komut, zaman aşımı, eksik harita, Shipping paketine sızan test haritası ve eksik eşleme reddedildi. Geçişler farklı çalıştırmalara aitse, sınır kaymışsa veya zaman aşımı yanlış geçişteyse iz denetiminin durduğu doğrulandı. |
| [Debug çalıştırıcısı](../../UnrealExtendedDebug/Scripts/test_run_playtest.py) | 12/12 | Kasıtlı ikinci deneme hatası, eski rapor, çökme, zaman aşımı, karışmış kimlikler, senaryo bütünlüğü, D3D11 seçimi ve her beklemeye ait varlık isteği, tamamlanma ve bırakma sırası denetlendi. |
| [PerfSentinel analizleri](../../UnrealExtendedPerfSentinel/Scripts/tests/) | 37/37 | Yapay kayıtlarda sıfır P99 referansı, eksik ölçüm, sürüm farkı, işaret eşleştirme, aşama sınırları, paket sayımı, eski CPU sayaçları ve rapor gizliliği sınandı. |

```powershell
python -B -m unittest discover -s Tests/PluginPlans -v
python -B -m unittest discover -s UnrealExtendedDebug/Scripts -v
Push-Location UnrealExtendedPerfSentinel/Scripts
python -B -m unittest discover -s tests -v
Pop-Location
```

## Motor ve oyun

[Deneme komutları](README.md) ayrı derleme, otomasyon, geçiş profili, girdi ve ses, paket ve oyun adımları üretir. Her adımın kanıtı ayrı değerlendirilir. Bir hedefin derlenmesi, o oyunun çalıştığını veya paketlendiğini göstermez.

### İlk derlemelerde bulunan sorunlar

- UE 5.6'da [oyuncu sunumu](../../UnrealExtendedFramework/Source/UnrealExtendedFramework/Systems/UI/EFPlayerPresentationSubsystem.cpp) derlenirken `LOCTABLE` tanımsızdı. Makronun bulunduğu `Internationalization/StringTableRegistry.h` başlığı doğrudan eklendi.
- UE 5.8'de [senaryo](../../UnrealExtendedDebug/Source/ExtendedDebug/Private/EDbgScenario.cpp), [girdi kaydı](../../UnrealExtendedDebug/Source/ExtendedDebug/Private/EDbgRecording.cpp), [çeviri geçmişi](../../UnrealExtendedFramework/Source/UnrealExtendedFrameworkEditor/Localization/Review/EELocReviewStore.cpp) ve [performans panosu](../../UnrealExtendedPerfSentinel/Source/UnrealExtendedPerfSentinelEditor/PerfSentinelReportView.cpp) JSON anahtarlarını `FString` olarak varsayıyordu. `FSharedString` anahtarları da uzunlukları korunarak okunuyor. Senaryo kimlikleri hâlâ büyük ve küçük harfe duyarlı.
- Farklı motor sürümleri aynı anda çalışırken UnrealBuildTool'un ortak günlük dosyası çakıştı. [Sürücü](validate.py) artık her derlemeye kendi çalıştırma dizininde ayrı bir `-Log` yolu verir. İlk hatadan sonraki adımlar aynı izole proje kopyasında ayrı ayrı yürütüldü.
- UE 5.6 ilk açılışta ayar nesnelerini eklenti `ExtendedSettingsTags.ini` dosyasını yazmadan önce kurdu. `Settings.Display.DisplayMode` ve diğer etiketler bulunamadı. Sürücü yeni deneme projesine [CSV](../../UnrealExtendedFramework/Source/UnrealExtendedFramework/ModularSettings/Tags/ExtendedSettingTags.csv) içindeki 61 etiketi önceden yazıyor. Dosya eklentinin ürettiğiyle satır satır eşleşti. Bu değişiklik mevcut oyun projelerini değiştirmez.
- UE 5.8 ağ sürücüsü olmayan tek oyunculu bir dünyada yerel oyuncuyu tek başına ağ kipinden çıkarmıyor. İlk çalıştırmada `PlayerOwnership`, `PlayerReplication` ve `PlayerSaving` başarısız oldu. [Test dünyası](../../UnrealExtendedFramework/Source/UnrealExtendedFramework/Tests/EFSettingsPlayerTests.cpp) yerel denetleyiciyi `GameModeBase` gibi `SetAsLocalPlayerController()` ile işaretliyor. Üç testin beklentileri değişmedi.

### UE 5.6.1

| Denetim | Sonuç |
|---|---|
| Win64 derlemeleri | `PlanTrialEditor` ve `PlanTrial` Development derlendi. |
| Taze proje | Derlenen editör modülleriyle yeni bir proje kopyasında `PlanTrialAssets -Controls` 10 varlık üretti. Mevcut dosya, hata ve uyarı sayıları sıfırdı. |
| Profil ve denetimler | `EFValidateTransitions -RequireProfiles` 1 profil, `EFValidateControls -RequireInput -RequireAudio` 1 satır, 1 eşleme bağlamı, 2 değiştirici kullanımı ve 1 ses profili buldu. Hata yoktu. |
| Bağımlılıklar | `EFAssetAudit -RequireComplete` 5 paket gezdi, 4 aday değerlendirdi. `DA_TrialAudio` üzerinden `Mix_Trial` ve `SC_Trial`, `IMC_Trial` üzerinden `IA_Trial` bulundu. Beklendiği gibi bu iki kökten `DA_TrialSettings` bulunmadı. Kapsam boşluğu sayısı sıfırdı. Bu tarama yalnızca açıkça verilen kökleri kapsar. |
| NullRHI otomasyonu | [Sürücü](validate.py) 109 testi doğruladı. Foundation 42, Framework 49, Debug 11, PerfSentinel 7. İlk çalıştırmada `Assets.Batch` ile `Platform.CancelQueuedCopies` başarısız oldu. Foundation testlerindeki soyut sınıf örneği ve bekleyen çağrı sayısı düzeltildikten sonra tamamı geçti. |
| Ek otomasyon | Ayrıca 77/77 test geçti. Foundation 26, yerelleştirme ve günlük 37, Framework 14. Üç test uyarı içerdi. Debug kapalı ayarıyla ayrı süreçte yalnızca `UnrealExtendedDebug.Disabled` çalıştı ve geçti. |
| Son tekrar | Konsol komutunda varlık kontrolü için `IsNameRegistered` kullanıldı. `OverallQualityAlone` testi kendi oyun örneği bulunmayan bir dünyaya bağlandı. Son ana raporda 109 başarı, 0 uyarılı sonuç, 0 hata vardı. |
| Development paketi | Derlenmiş oyunu `BuildCookRun -skipbuild -nocompileeditor -nodebuginfo` ile paketledik. Çalıştırılabilir dosya, üç test haritası ve altı denetim varlığı arşivde bulundu. `UnrealPak -List` denetimi geçti. |

### UE 5.8.4

| Denetim | Sonuç |
|---|---|
| Taze proje | `PlanTrialAssets -Controls` 10 varlık üretti. İlk açılışta IoStore kapalıyken Zen Store'un açık kaldığı uyarısı çıktı. Deneme sürücüsü artık ikisini birlikte kapatıyor. |
| Profil ve denetimler | `EFValidateTransitions -RequireProfiles` 1 profil, `EFValidateControls -RequireInput -RequireAudio` 1 satır, 1 eşleme bağlamı, 2 değiştirici kullanımı ve 1 ses profili buldu. İki komutta da hata ve uyarı yoktu. |
| Bağımlılıklar | `EFAssetAudit -RequireComplete` 5 paket, 4 aday ve 0 kapsam boşluğu bildirdi. |
| NullRHI otomasyonu | Yerel denetleyici düzeltmesinden sonra 109/109 başarı, 0 uyarılı sonuç, 0 hata. Foundation 42, Framework 49, Debug 11, PerfSentinel 7. UE 5.6.1'de de aynı değişiklikle ana testler tekrarlandı ve aynı sonuç alındı. |
| Ek otomasyon | 77/77 test geçti. İki HTTP testi ve `Pool.AcquireAndRelease` uyarı içerdi. Debug kapalı ayrı süreçte yalnızca `UnrealExtendedDebug.Disabled` çalıştı ve geçti. |
| Development paketi | Win64 editör ve oyun hedefleri derlendi. `UnrealPak -List` ile üç test haritası ve altı denetim varlığı doğrulandı. D3D12 ile altı temel senaryo geçti. PerfSentinel kaydının ayrı sonucu aşağıda. |
| Shipping paketi | Win64 Shipping derlendi, paketlendi ve açıldı. `UnrealPak -List` içinde `Entry` ve altı denetim varlığı bulundu. Üç geliştirme haritası yoktu. |
| Shipping açılışı | [Sınırlı açılış denetimi](check_shipping.py) `1485fee6-b5d8-4175-8dfa-dc06a1944d81` kimliğiyle geçti. `Entry` oynanırken üç saniye boyunca yerel oyuncu ve 960×540 oyun görüntüsü vardı. Kapı, iz ve envanter seçeneklerine rağmen yeni kullanıcı dizininde Debug veya PerfSentinel dosyası oluşmadı. Süreç 0 döndürdü. |

Ana otomasyon sayıları `index.json` içindeki test sonuçlarıdır. 5.8.4 editörünün testlerden önceki başlatma günlüğünde iki Wintab sürüm sorgusu ve iki `Condition failed` hatası vardı. Ayrıca `-game` başlatılırken motorun deneysel ToolsetRegistry eklentisi PythonTestRunner sınıfını bulamadı. Bu çalışmada çizim tableti, Python araç kaydı, Shipping girdi dinleyicileri ve ağ istekleri doğrulanmadı.

### Bağımsız oyun ve izler

UE 5.6.1 ve 5.8.4, Windows, D3D12. Her sürümde hem `UnrealEditor -game -windowed` hem de paketli Win64 Development oyunu çalıştırıldı. Aşağıdaki satırlar ayrı süreçlerde, `--gameplay-trace --asset-trace` ile doğrulandı. Hiçbir iz satırı düşmedi.

| Senaryo | Sonuç | Oyun olayları | Varlık olayları |
|---|---|---:|---:|
| DepotDoor, kasıtlı hata | Yalnızca 2. denemenin 2. adımında `Door.Open` yanlış. Çalıştırıcı beklenen 1 koduyla kapandı. | 14 | 0 |
| DepotDoor | Üç deneme ve temizlik başarılı. | 14 | 0 |
| InventorySameMap | İstek zaman aşımına uğradı, ekran ve istek temizlendi. | 4 | 3 |
| InventoryHoldLifecycle | İlk bırakma aynı çağrıda kapandı. İkinci bırakma etkisiz kaldı. Yeni istek duraklatılmış oyunda zaman aşımına uğradı. | 6 | 6 |
| InventoryMenu | Menü açılıp kapandığında bekleme ve katman korundu. | 4 | 3 |
| InventoryHarbor | Harita değişti, zaman aşımı yeni dünyanın başlangıcından ölçüldü. | 4 | 3 |

Kasıtlı hatada oyun `RequestExitWithStatus(false, 1)` çağrısına rağmen 0 döndürebiliyor. [Çalıştırıcı](../../UnrealExtendedDebug/Scripts/run_playtest.py) yalnızca Windows'taki kasıtlı kapı denemesinde bu sonucu kabul eder. UE 5.8.4 editör oyununun bildirdiği `WindowsEditor` da bu kapsama eklendi. Tüm denemelerin, gözlemlerin, hata konumunun ve temizliğin doğrulanması zorunludur. Çalıştırıcı doğrulanan hatada 1, eksik veya tutarsız kanıtta 2 döndürür.

### PerfSentinel

UE 5.6'da oyun açıldıktan sonra başlatılan standart kayıt çözümlenirken `Meta` ve `MemAlloc` hataları görüldü. Analiz dosyasının yazılması tek başına başarı sayılmadı. Envanter denemesi `LightweightBaseline` ve `-tracetailmb=0` ile yeniden çalıştırıldı. [Çözümleyici](analyze_inventory.py) aynı sürümün `PerfSentinelAnalyze` komutunu, Python analizini ve salt okunur SQLite denetimini tamamladı.

- Liman koşusu `Run_45e882b612e64bf1ac5e9b931bd668a9` içinde `I1_A1_T2` için `map_load` 62,9121 ms, `post_load` 1108,6666 ms sürdü. İki aşama aynı harita yükleme anında birleşti. Varlık isteğinin geçiş kimliği de 2 idi. Rapor 444 metrik kaydı içerdi.
- `Run_6671ca5da2514a9da0efffa1634afa80` iki ayrı geçiş ve 470 metrik kaydı üretti. İlk bekleme 401,4568 ms sonra bırakıldı. İkinci bekleme duraklatılmış oyunda 1028,0821 ms sonra zaman aşımına uğradı. Her iki işaret de kendi varlık isteğinin kimliğiyle eşleşti.
- Paketli Development oyununda `Run_45dd5522eff94ff1a9b3e64f2fba7640` liman geçişi 126 metrik kaydı üretti. Harita yükleme 94,7281 ms, yükleme sonrası bekleme 1063,6532 ms sürdü. Üç izde de `FoundationAssets` alanındaki istek, başarı ve bırakma sayaçları bekleme sayısıyla eşleşti. [Varlık karşılaştırması](asset_metrics.py) kayıtlı ve kayıtsız liman koşularında birer tamamlanan istek buldu. Tek örnekten performans sonucu çıkarılmadı.
- Ham izde 341 oyun karesi vardı. Tümü odak dışı olduğundan çözümleyici kare dağılımına hiçbirini katmadı. Bu koşudan P95, P99 veya takılma oranı çıkarılamaz.
- Yerel kanıtta `objects` ve `stack_samples` sağlayıcıları `not_applicable`, katalogda `unsupported` idi. Ağ örneği dosyasındaki iki satırda da `raw_ping_ms` yoktu. Bağımsız oyun ağ gecikmesini sınamaz.

#### UE 5.8.4 kayıtları

- D3D12 editör oyununda `Run_51a8d5a213ac463886d099babc7766c4` için 2709 metrik kaydı doğrulandı. `I1_A1_T2` harita yüklemesi 66,0646 ms, yükleme sonrası bekleme 1088,0392 ms sürdü. İstek, başarı ve bırakma sayaçları birer kez arttı. Kayıttan önceki tek kare dışarıda bırakıldı. Odaktaki 356 karede p95 5,1 ms, p99 21,4 ms ve en uzun kare 126,0 ms idi. Boş haritadaki 1,6 saniyelik bu örnekten performans eşiği çıkarılmadı.
- `Run_3d7596bff11e418aa50b8496ac41fbe8` için 539 metrik kaydı ve ikişer istek, başarı ve bırakma doğrulandı. `I1_A1_T2` 403,6668 ms sonra bırakıldı. `I1_A1_T3` duraklatılmış oyunda 1021,0988 ms sonra zaman aşımına uğradı.
- Yerel `objects` ve `stack_samples` sağlayıcıları 5.8.4'te erişilebilirdi, örnek sayıları sıfırdı. Katalog ölçüm durumunu `unavailable` gösterdi. Veri ürettikleri durum ve gerçek ağ gecikmesi açık kaldı.
- İlk liman özetinde tüm işlemcinin %506,14 kullanıldığı yazıyordu. [Çalışma zamanı](../../UnrealExtendedPerfSentinel/Source/UnrealExtendedPerfSentinel/PerfSentinelRuntimeMonitor.cpp) iki `FCPUTime` alanını ters yazmıştı. [Çözümleyici](../../UnrealExtendedPerfSentinel/Scripts/perf_sentinel_analyze.py) eski kaydın eşleşen alanlarını bellekte düzeltti. 16 mantıksal çekirdekte oran tek çekirdeğe göre %506,14 ve tüm işlemciye göre %31,63 idi. Editör modülü yeniden derlendi. `Run_fe848dd4d8324ef0a42217866b74aa6f` doğrudan %29,96 toplam ve %479,32 tek çekirdek karşılığı yazdı. Önceden paketlenmiş oyunlarda ham sayaçlar eski sıradadır.
- [x] Win64 Development paketinde D3D11 ile iki ayrı liman kaydı ve aynı sürümde çözümleme geçti. `--dx11` ile çalıştırılan `Run_324b9ae8e3434ec1a70b3345117a9cee` 576 metrik kaydı, birer istek, başarı ve bırakma üretti. Harita yükleme 67,7972 ms, yükleme sonrası bekleme 1109,4999 ms sürdü. 361 karenin tümü odak dışındaydı.
- [ ] Aynı paketin D3D12 kaydını temiz çıkışla tamamla. `Run_e48e687d0c5a462e9542f8344cd1bb95` ve tekrarında senaryo başarılı yazıldı, ancak günlük kapandıktan sonra süreç 777003 (`CrashReporterCrashed`) döndürdü. Çalıştırıcı her ikisini de reddetti. İz arabelleğini 4 MB yapmak, varlık izlemesini veya iz iş parçacığını kapatmak sonucu değiştirmedi. Kök neden belirlenmedi.

UE 5.6 Shipping, tek ve çok oyunculu PIE, adanmış sunucu, World Partition, MoviePlayer kipleri, yoğun sahne ölçümü ve fiziksel ses aygıtları bu denemelerin kapsamı dışında kaldı.
