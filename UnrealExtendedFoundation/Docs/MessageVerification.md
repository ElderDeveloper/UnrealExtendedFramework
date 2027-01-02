# Merkezi olay sisteminin doğrulama kaydı

[Geçiş kılavuzu](MessageMigration.md) · [Kabul listesi](UnifiedEventSystem.md) · [Ölçüm tablosu](MessageBenchmark.csv)

## Foundation 1.18.1

Gönderilmeyen ileti artık günlükte uyarı veriyor. Save dışındaki eklentiler Foundation 1.18 istiyor, eski sürümler için tutulan kod dalları kaldırıldı. Bu dallara ait on kayıt silinince [envanterde](../../Tests/PluginPlans/events.txt) 250 kaynak kaydı kaldı.

| Kontrol | Sonuç |
|---|---|
| `python -B -m unittest discover -s Tests/PluginPlans` | 66 test geçti. Yeni test, eklentilere eski sürüm dalı eklenirse başarısız oluyor. |
| Önişlemci karşılaştırması | Değişen C++ dosyalarının eski ve yeni hali, Foundation 1.18 ile derleyicinin göreceği biçimde karşılaştırıldı. Bilerek değiştirilen 16 dosya dışında fark yok. |
| Bağımsız C++20 denemesi | İleti sistemi, oynanış eylemi, olay izi ve katalog kaynakları ile 12 testi, motor yerine kullanılan sınıflarla derlenip geçti. ASan, UBSan ve TSan hata bildirmedi. Yeni uyarı beklentileri önceki kodda başarısız oldu. |

UHT ve Unreal derlemesi çalıştırılmadı. Motor kurulumunda `ExtendedFoundation.Messages.Refusals` ile `Messages.Contracts`, `GameplayTrace` ve `QuestPlugin.Actions` gruplarını çalıştır.

## Foundation 1.18

Save dışındaki 18 eklentinin yayın ve abonelik yolları yeniden incelendi. [Envanter](../../Tests/PluginPlans/events.txt) 19 eklenti, 72 modül, 94 kanal ve 260 kaynak kaydı içeriyor. Mevcut dört Save sözleşmesi değişmedi. On eski dinleyici bağlantısı uyumluluk için envanterde `compat:` ile işaretli.

| Kontrol | Sonuç |
|---|---|
| `python -B -m unittest discover -s Tests/PluginPlans` | 65 test geçti. Eksik, yinelenen ve atlanan olay testleri rapor kabulünü durduruyor. |
| `python -B Tests/PluginPlans/validate.py --asset-checks` | 29 Foundation, 36 PerfSentinel ve 13 Debug testi geçti. |
| `event_inventory.py` ve `integration.py prepare` | Kaynak taraması onaylı listeyle eşleşti. Üretilen projenin 94 kanal kaydı dosyayla bire bir aynı. |
| Bağımsız C++20 denemeleri | Üretim kodundan alınan metotlar ve motor yerine kullanılan test nesneleriyle kaynak, ömür, iç içe yayın, iptal ve iki oyuncu sınandı. Foundation denemesinde ASan ve UBSan açıkken 128 bin çağrı tamamlandı. Quest, Gameplay, GAS, Firebase, sağlayıcılar ve SQL Gameplay için ayrı denemeler çalıştırıldı. |
| Ek SQL kontrolleri | `UnrealExtendedSQL/Tests/test_policy_parity.py` içindeki iki test dışarıdan sağlanan `Documents/UnrealExtendedSQLEditor.html` bulunamadığı için tamamlanamadı. |

Bu kontroller UHT, Unreal Editor veya canlı SDK çalıştırmaz. Motor kurulumunda `ExtendedFoundation.Messages.SourceRouting`, `UnrealExtendedFramework.AudioDevices.Options`, `UnrealExtendedFramework.AudioDevices.VoiceRoute`, `UnrealExtendedFramework.ModularSettings.ScopedCommits`, `QuestPlugin.Actions.DirectiveMessages`, `UnrealExtendedFirebase.Client.MessageRouting`, `UnrealExtendedPlayFab.Messages.Routing`, Gameplay, GAS ve SQL testlerini [birleşik filtre](../../Tests/PluginPlans/integration.py) ile çalıştır. `PlanTrial.Messages.NetworkPIE` ayrı bir çalıştırmada ikinci yerel oyuncunun cihaz değişimini ve yanlış kaynaktan gelen olayın reddini de sınar.

## Foundation 1.17

Ana daldaki `51cec171` üzerine uygulanan geçişte 19 eklenti ve 72 modül tarandı.
[Envanter](../../Tests/PluginPlans/events.txt) 65 tipli mesaj, iki boş sinyal ve 171 kaynak kaydı içeriyor.
[PlanTrial](../../Tests/PluginPlans/integration.py) 19 eklentiyi tek projede hazırladı.
[Canlı katalog testi](../../Tests/PluginPlans/PlanTrialCatalog.cpp) 67 kayıt için etiket, sahip,
yansıtılmış veri tipi, yetki ve Analytics alanlarını çalışma anında sınayacak.

- `python -B -m unittest discover -s Tests/PluginPlans` ile 64 çevrimdışı test geçti.
  Bu sayı envanterin altı testini içerir. Eksik sonuç yerine adı benzer bir alt testin geçmesi de reddedilir.
- `python -B Tests/PluginPlans/validate.py --asset-checks` ile Foundation, PerfSentinel ve Debug için
  sırasıyla 29, 36 ve 13 test geçti.
- Geçici C++20 denemelerinde üretim yöntemleri motor bağımlılıklarının yerine test nesneleriyle çalıştı.
  ASan ve UBSan altında aynı mağaza yanıtının on iş parçacığından gelmesi, iptal, profil ve sağlayıcı
  değişimi, kapanış, görev kapsamı, yükleme geçişleri ve oyun sonuçlarının yeniden giriş davranışı sınandı.
- Analytics ve Meta çevrimdışı doğrulayıcıları geçti. Steam ve EOS arayüz geçişleri yerel test nesneleriyle sınandı.

Bu ortamda Unreal Engine yok. UHT, editör otomasyonu, PIE, paketli hedefler ve canlı SDK oturumları için
aşağıdaki kabul sonuçları bekleniyor. Önceki performans ölçümleri yalnızca 1.16 sürümünü kapsıyor.

## Foundation 1.16 arşivi

Foundation 1.16.0 hedefleniyor. Önceki dağıtıcı için `95ab77d6`, ana daldaki Save ve platform güncellemeleri için `086c4bfa`, modüler ayar değişiklikleri için `0e25daeb` kullanıldı. Bu kayıtta motor derlemesi, gerçek sağlayıcı oturumu veya cihaz doğrulaması bulunmuyor. Önceki sürümlerin başarı sonuçları bu sürüme aktarılmadı.

<a id="offline"></a>

## Bu ortamda çalıştırılan kontroller

| Kayıt | Kapsam | Sonuç |
|---|---|---|
| `event_inventory.py` | [İncelenen envanter](../../Tests/PluginPlans/events.txt), [CI](../../.github/workflows/extended-checks.yml) | 19 eklenti, 72 modül, 45 kanal. Yerel çağrıların dosya ve satırlarını içeren CSV ayrı üretilir. |
| `test_event_inventory.py` | Sahip, tip, ikinci dağıtıcı, yinelenen yayın, eksik eklenti, sürüm, hedef türü, C++ ağ kuralları | Dört çevrimdışı test geçti. |
| `test_integration.py`, `test_validate.py`, `test_check_shipping.py` | Eksik, yinelenen, atlanan ve hatalı raporlar, bozuk sandık zinciri, geç sonuç, yanlış alıcı, eksik paket kanıtı | PlanTrial sürücülerinin 62 testi geçti. Sentetik raporların kabul ve ret kuralları sınandı. |
| `validate.py --asset-checks` | Foundation, PerfSentinel ve Debug sürücüleri | 29 + 36 + 13 test geçti. Varlık karşılaştırması ve genişletilmiş deneme projesinin oluşturulması başarılı. |
| C++20, ASan ve UBSan | Gerçek `EFMessageSubsystem.cpp`, `EFMessageCatalog.cpp`, `EFGameplayAction.cpp` ve başlıkları. Motor nesneleri, yansıma, kapsayıcılar ve iz bağımlılıkları için geçici test karşılıkları | Shipping ve iz seçeneklerinin dört birleşiminde sözleşme, yetki, başka dünya, yeniden giriş, sıra, 16 katman, 64 kayıt, ölü sahip, kapanış ve 19 × 90 teslim kontrolleri geçti. |
| C++20, iç içe yayın | Üretim kodundaki `FDispatch`, `Record` ve `BroadcastInternal` ile bir eylem ve iki alt mesaj. Motor ve eylem açıklaması test karşılıkları kullandı. | Tek zincir, iki doğru üst kimlik, sırasıyla sıfır ve bir dinleyici, gizli içeriğin atılması ve geçmişe girmeyen ret doğrulandı. |
| Eklenti kodu | Aynı yöntemle yükleme ve animasyon sırasında yeniden giriş, ayar özeti, görev revizyonu, SQL işlem tekrarı, Analytics yönlendirmesi, oturum ve yeniden deneme | Geçici C++ kontrolleri geçti. 39 oyun tarafı dosyasında iki Foundation sürümü ve iki hedef için 156 ön işlemci kontrolü geçti. |

Geçici C++ çalışmaları motor bağımlılıklarını taklit etti. UHT, Blueprint sanal makinesi, ağ sürücüsü ve gerçek nesne ömrü için aşağıdaki motor testleri gereklidir. Tekrarlanabilir çevrimdışı kontroller depo kökünden çalışır.

```sh
python -B Tests/PluginPlans/event_inventory.py --csv event-sites.csv
python -B -m unittest discover -s Tests/PluginPlans
python -B Tests/PluginPlans/validate.py --asset-checks
python -B Tests/PluginPlans/asset_acceptance.py --output AssetEvidence
```

Envanterde `plugin` satırı modülleri ve hedeflerini, `channel` satırı sahibi, yapıyı ve ek seçenekleri, `site` satırı bildirim veya aboneliğin dosyasını ve sayısını verir. Kaynak değişikliğini incelemek için `--candidate` ile ayrı bir dosya yaz. Mevcut envanterle fark varsa komut hata verir. CSV, yerel delege ve SDK çağrılarının kaynağını da listeler. Statik tarama çağıran iş parçacığını çalışma anında belirleyemez. SDK sağlayıcısı kendi iş parçacığından dönebilir. Ortak yayın oyun iş parçacığında yapılır. Tarama, yeni yardımcı fonksiyonların anlamını veya koşullu derleme dallarının aynı anda çalışıp çalışmadığını kanıtlamaz.

<a id="bench"></a>

## Dağıtıcı ölçümü

[36 satırlık sonuç tablosu](MessageBenchmark.csv) Linux üzerinde GCC 14, C++20, `-O2`, AMD EPYC 9V74 ve sabit CPU ile alındı. Eski ve yeni kaynaklardan dağıtım, tip filtresi, geçmiş ve iz fonksiyonları aynı taşınabilir düzenekte karşılaştırıldı. Zaman ölçümü iş parçacığı CPU süresidir. Her hücrede 128 ısınma yayını ardından 21 × 128 yayın var. İki sürüm dönüşümlü olarak yedi kez ölçüldü. Tablodaki değerler yedi çalışmanın ortancasıdır. P50 ve P95, 128 yayınlık grupların yayın başına ortalama süresinin yüzdelikleridir.

- Toplam 677.376 ölçülen yayında teslim ve beklenen iz kaybı sıfırdı. Isınmadan sonra tutulan bellek artmadı.
- İz kapalı, 16 karakter ve bir dinleyicide P50 100,9 ns'den 112,8 ns'ye çıktı. Kapalı durumda ek tahsis yoktu. 64 satırlık geçmişin bu düzenekteki boyutu 2.048 bayttan 4.096 bayta çıktı.
- İz açık, aynı hücrede P50 109,3 ns'den 542,1 ns'ye çıktı. 1.15 genel yayınlarda iz üretmiyordu. 1.16 her yayın için bir satır üretiyor.
- Geçici kabul sınırları iz kapalıyken P50 artışı için 100 ns veya %15'in büyüğü, P95 için 250 ns veya %25'in büyüğüdür. Ek tahsis, canlı dinleyici sızıntısı ve kayıp kabul edilmez. Büyük veri ve 32 dinleyicide P95 3.623,9 ns'den 5.936,1 ns'ye çıktı ve sınırı geçti. Bağımsız ikinci çalışmada aynı hücre 6.371,6 ns ve 6.077,0 ns ölçüldü. Bu kez büyük veri ve bir dinleyici hücresi sınırı geçti. İki çalışmada da kayıp yoktu. Değişken P95 motor içinde tekrar ölçülmeden performans kabulü kapatılmamalı.

[Motor ölçümünü](../Source/ExtendedFoundation/Private/Tests/EFMessageBenchmark.cpp) aynı dosyayı önceki sürümün test klasörüne de koyarak iki temiz Development Editor oturumunda çalıştır. Inspector kapalı ve `Extended.Messages.Log=0` olmalı. `ExtendedFoundation.Messages.Benchmark` aynı 18 hücreyi, 512 aboneliği ve yeni oyun örneğini denetler. `Calls=-1` sayaç bulunmadığı anlamına gelir. Bu durumda `-trace=default,memory` kaydını incele. Sonuçları motor sürümü, commit, hedef ve donanım bilgisiyle sakla.

<a id="matrix"></a>

## Eklenti başına kabul testleri

Aşağıdaki testler Unreal çalıştırıcısına aittir. Her satırın son sütununda motorla çalıştırılacak test veya grup yer alır. Eklenti adlarında ortak `UnrealExtended` öneki atlandı.

| Eklenti | Ortak yayın ve yerel kalan yol | Kabul testi |
|---|---|---|
| Foundation | Sağlayıcı, arayüz, lobi, birincil yazım ve takipli yükleme sonuçları. Öğe listesi ve kira sahibinde kalır. | `PlanTrial.Messages.Catalog`, `ExtendedFoundation.Messages`, `ExtendedFoundation.Platform.MessageLifecycle`, `ExtendedFoundation.Platform.WorkerCompletion`, `ExtendedFoundation.Platform.Lobbies.CreateFindJoin`, `ExtendedFoundation.GameplayTrace` |
| Framework | Yükleme durumunu okuyan sunum, altyazı bitişi ve kesinleşen ayar. UI bağları ve her kare ölçümü yerel. | `UnrealExtendedFramework.LoadingScreen.PlayerNotices`, `UnrealExtendedFramework.Subtitle.Routing`, `UnrealExtendedFramework.LoadingScreen.Messages`, `UnrealExtendedFramework.ModularSettings.CommitMessages` |
| Gameplay | Yetkili etkileşim, yerleştirme eylemi ve satranç sonucu. Önizleme ve oturum aşamaları ödül sayılmaz. | `UnrealExtendedGameplay.Actions.ChessGameEnded`, `UnrealExtendedGameplay.Placement.TrackedPreview`, `UnrealExtendedGameplay.InteractionSystem.Regression` |
| GAS | Yetenek verildiğinde bildirim, kesinleşince tek eylem. Tahmin ve bitiş geri çağrıları GAS'a ait. | `UnrealExtendedGAS.Actions.AbilityCommitted` |
| Quest | İlk eşleşen kural ve kesinleşen görev revizyonu. Kopyalanan durumdan eylem üretilmez. | `QuestPlugin.Actions.FactMessages`, `QuestPlugin.Actions.Routing`, `QuestPlugin.Actions.Trace` |
| Animation | Başlangıç, işaret ve son durum oynatma kimliğiyle gönderilir. Her adım yerel kalır. | `UnrealExtendedAnimation.Runtime.Messages` |
| SQL | Oturum açılışı ve kapanışı. Kalıcı imleç yalnız okuyucunun onayıyla ilerler. | `UnrealExtendedSQL.Stress.Events.Messages` |
| SQLGameplay | Profil bazlı alarm, ilk ödül, envanter, görev ve diyalog sonucu. İstek, makbuz ve tekrar yönetimi SQL'de. | `UnrealExtendedSQLGameplay.Rules.AlarmMessages`, `UnrealExtendedSQLGameplay.Rules.CommitMessages`, `PlanTrial.Chest.SingleReward` |
| Save | Dört mevcut kanala Foundation sözleşmesi. Dosya ve eşitleme kodu değişmedi. Başarısızlık ve yedek işaretleri örnek mesajlarla sınanır. | `PlanTrial.Chest.EventCompatibility` |
| Steam | Ana sağlayıcı sonucu Foundation tarafından bir kez yayımlanır. Ek hedef kendi sonucunu ortak akışa yazmaz. | `UnrealExtendedSteam.Messages.Lifecycle`, `ExtendedFoundation.Platform.AlsoSendTo`, `UnrealExtendedSteam.Platform` |
| EOS | Kabul ve giriş ayrı kalır. SDK geri çağrısı Foundation lobi katmanına gider. | `UnrealExtendedEOS.Messages.Lifecycle`, `ExtendedFoundation.Platform.Lobbies.Invites`, `UnrealExtendedEOS.Lobbies` |
| Discord | Bağlantı değişimi, katılma talebi ve davetle katılım ayrıdır. Sır yalnız mevcut teslim veya bekleyen davet API'sinde kalır. | `UnrealExtendedDiscord.Subsystem.ReentrantConnect`, `UnrealExtendedDiscord.Subsystem.OnAndOff`, `UnrealExtendedDiscord.Subsystem.Invites` |
| Meta | Geçerli durum değişimi. Eski delege uyumluluk için kalır. | `UnrealExtendedMeta.Analytics.PermissionWindow`, `UnrealExtendedMeta.Runtime.Lifecycle`, `UnrealExtendedMeta.Runtime.Trace` |
| Firebase | 11 kanal. Remote Config güncellemesi ve etkinleştirmesi ayrı. İleti içeriği Analytics'e aktarılmaz. | `UnrealExtendedFirebase.Blueprints.ListenersAndLibrary`, `UnrealExtendedFirebase.Client.RealtimeRemoteConfig`, `UnrealExtendedFirebase.Blueprints.RemoteConfigUpdates` |
| PlayFab | Oturum değişimi ve Foundation Analytics hedefi. Yeniden denemede aynı olay kimliği korunur. | `UnrealExtendedPlayFab.AnalyticsSink.LoginOwnership`, `UnrealExtendedPlayFab.AnalyticsSink.AccountRetry`, `UnrealExtendedPlayFab.Session` |
| Analytics | Yönlendirme kökleri birleştirilir. Hesap ve kayıt izni yerel kapsamda tutulur. | `ExtendedFoundation.Analytics.ForwardedMessages`, `UnrealExtendedAnalytics.Runtime.ActionOwners` |
| Debug | F10 ve isteğe bağlı oyun izi aynı örneği okur. Varlık izi ayrı kalır. | `UnrealExtendedDebug.Cheats`, `UnrealExtendedDebug.Runner`, `UnrealExtendedDebug.GameplayTrace`, `UnrealExtendedDebug.AssetTrace` |
| PerfSentinel | Kayıt ve analiz süreç kapsamındadır. Kare verisi yerel. | `PerfSentinel.Analysis.ProcessEvents` |
| Atlassian | İstek ve bağlantı sonucu editör veya süreç kapsamındadır. Kimlik ve içerik gönderilmez. | `ExtendedAtlassian.Client.RetryAfterThenSuccess` |

## Motor ve ağ geçidi

1. UE 5.6, 5.8 ve 5.9 için ayrı dizinlerde önce yalnız Foundation'ı ve önceki proje örneğini derle. [PlanTrial](../../Tests/PluginPlans/README.md) ile Editor, Development ve Shipping hedeflerini çalıştır. Eski sürümdeki mesaj, iz, lobi, yükleme, sandık ve hesap davranışını da temiz bir çalışma dizininde kaydet.
2. [Genişletilmiş proje](../../Tests/IntegratedVerification.md) için `integration.py prepare`, `filter` ve `check` kullan. `ChestTrial.json` içinde kazanan eyleme bağlı tek görev, envanter ve ödül, doğru adım ve uzak oyuncu beklenir. Ödülsüz iptal ve gözlem kapalıyken tekrar için ilgili eklentinin testini de çalıştır.
3. Aynı genişletilmiş projede normal editörle ayrı bir ağ oturumu aç. Aşağıdaki PowerShell örneği bütünleştirme kılavuzundaki değişkenleri kullanır. İki istemci, listen server ve ek bölünmüş ekran oyuncusu gerekir. Kapanan alt bağlantıdan sonra yeni sıra kabul edilmeli. Fiziksel bağlantının kesilip tekrar kurulmasını ve özellik kapalıyken sıfır ek RPC trafiğini ağ kaydında ayrıca doğrula.

```powershell
$networkEditor = "$engine/Binaries/Win64/UnrealEditor.exe"
& $networkEditor @common '-ExecCmds=Automation RunTests PlanTrial.Messages.NetworkPIE' "-ReportExportPath=$trial/Reports/Network"
python -B Tests/PluginPlans/integration.py check-network "$trial/Reports/Network/index.json"
```

4. Paketlenmiş denemede `check_shipping.py` tek yerel teslim, etkin viewport ve kapalı geliştirici araçları arar. Genişletilmiş seçim dışındaki senaryoları ilgili eklentinin test projesinde çalıştır. Sahte sağlayıcı, gerçek SDK ve cihaz sonuçlarını ayrı kaydet. Her hedef için test listesi, rapor, iz ve ölçüm dosyalarını aynı commit altında tut.
