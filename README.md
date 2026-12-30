# BraveStore

<p align="center">
  <img src="assets/logo_original.jpg" alt="BraveStore Logo" width="220" />
</p>

**BraveStore**, Nintendo Switch 2 için geliştirilmiş native (`.nro`, `libounce` / `ounce-devkit`) **GitHub Homebrew, Emülatör, Medya ve kaiHEN** mağaza/güncelleme uygulamasıdır.

---

## Özellikler / Features (v0.3.0)

- **Nintendo Store (eShop) Teması:** Nintendo Kırmızısı (`#E60012`) sol dikey sekme çubuğu, açık gri zemin, beyaz kartlar ve isteğe bağlı **Nintendo Dark** teması (`Ayarlar`).
- **3 Farklı Görünüm Modu:** Varsayılan **Izgara (Grid 3×3)**, **Liste (List + Önizleme)** ve **Kompakt (Tablo)** — `ZL/ZR` tuşlarıyla veya üst çubuktan dokunarak anında geçiş.
- **Sol Dikey Sekmeler:** `Tümü`, `Launcher`, `Emülatör`, `kaiHEN`, `Araçlar`, `Medya`, `Toplu Ekle`, `Ayarlar`.
- **Toplu Repo Ekleme ve GitHub Katalog Eşitleme:**
  - `catalog/repos.json` + `catalog/index.json` ile **0 GitHub API kotası** harcayarak tek tuşla toplu sürüm ve repo eşitleme.
  - Konsol içi `swkbd` ile virgülle ayrılmış çoklu `owner/repo` veya JSON URL ekleme.
  - SD karttan toplu içe aktarma: `sdmc:/config/bravestore/bulk_repos.txt` veya `bulk_repos.json`.
- **Güvenli Atomik Kurulum & Korumalı Dosyalar:** `.part` indirme, `NRO0` başlık + `SHA-256` doğrulama, `.bak` yedeği ve geri alma (rollback), `kaiHEN` hot-reload, kayıt/save ve özel yamalı dosya koruması (`standin.nso`, `kanso-loader.nro`, `*.cfg`, `prod.keys`).

---

## Kontroller / Controls

| Tuş | İşlev |
|---|---|
| `D-Pad / Sol Analog` | Gezinme (Izgara içinde en soldan tekrar `Sol` basınca yan sekmelere geçer) |
| `L / R` | Sekmeler arası geçiş |
| `ZL / ZR` | Görünüm modu değiştir (`Izgara` / `Liste` / `Kompakt`) |
| `A` | Detay / Seç / Çalıştır |
| `B` | Geri / İndirmeyi iptal |
| `Y` | Aktif sekmeyi yenile (`Tümü` sekmesinde önce `catalog/index.json` kullanır) |
| `X` | Tüm güncellemeleri kur |
| `+` | Hızlı tekli veya virgülle toplu repo ekle |
| `-` | Çıkış |

---

## GitHub'dan Toplu Repo Ekleme / Bulk Add on GitHub

1. **Web arayüzü üzerinden (`catalog/bulk-add.txt`):**
   - `catalog/bulk-add.txt` dosyasını açıp her satıra `owner/repo` (veya `owner/repo | Emulator`) yazıp commit edin.
   - GitHub Actions (`Catalog Sync & Bulk Repo Ingest`) otomatik çalışıp yeni repoları analiz eder, `catalog/repos.json` içine ekler ve `catalog/index.json` dosyasını günceller.
2. **GitHub Actions `workflow_dispatch`:**
   - **Actions → Catalog Sync & Bulk Repo Ingest → Run workflow** bölümündeki `add_repos` kutusuna virgül veya satır sonuyla ayrılmış repo listesini yazın.
3. **Katalog Dosyaları (Konsolun doğrudan okuduğu):**
   - `catalog/repos.json`: `https://raw.githubusercontent.com/ygecesefa/BraveStore/main/catalog/repos.json`
   - `catalog/index.json`: `https://raw.githubusercontent.com/ygecesefa/BraveStore/main/catalog/index.json`

---

## Derleme / Build

```bash
docker run --rm -v "$(pwd):/work" -w /work ounce-devkit:latest sh -c 'make clean && make -j4'
```

Çıktı: `build/bravestore.nro` (`sdmc:/switch/bravestore.nro` yoluna kopyalayın).
