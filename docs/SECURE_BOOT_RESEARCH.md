# Windows 7 UEFI Secure Boot & KB5017361 Research Report
# Windows 7 安全啟動（Secure Boot）與 KB5017361 一手查證報告

> **English TL;DR**
> Contrary to widespread October 2022 tech-media headlines claiming *"Microsoft quietly added native UEFI Secure Boot support to Windows 7 in KB5017361"*, primary-source verification of Microsoft's official `5017361.csv`, MSRC CVRF records, `microsoft/secureboot_objects`, and binary Authenticode/PE inspection shows:
> 1. **Not introduced in KB5017361**: The `bootmgfw.efi` (`6.1.7601.26022`, built `2022-07-07`) bundled in September 2022 rollup `KB5017361` originated two months earlier in **July 2022 (`KB5015861` / `KB5015862`)** to patch `CVE-2022-30203`. Signing Windows 7 ESU bootloaders with `Microsoft Windows Production PCA 2011` (SHA-256) was a side effect of Microsoft's post-2019 SHA-2 signing pipeline (`KB4474419` onward), not a dedicated Secure Boot feature backport.
> 2. **No Secure Boot OS implementation**: Even the latest ESU `bootmgfw.efi` and `winload.efi` contain **zero** Windows 8+ Secure Boot policy code (`SecureBoot`, `SetupMode`, `dbx`, `SBAT`, `EFI_IMAGE_SECURITY_DATABASE_GUID`). They pass firmware verification solely because their Authenticode signer (`Microsoft Windows Production PCA 2011`) happens to reside in legacy UEFI `db` stores.
> 3. **Does NOT replace UefiSeven on UEFI Class 3**: `KB5017361` never touched `vga.sys`, `vgapnp.sys`, or `bootvid.dll`. Pure **UEFI Class 3** (no CSM / no `INT 10h`) systems still freeze at *"Starting Windows"* without a GOP-to-INT10h shim such as **UefiSeven**.
> 4. **Incompatible with factory Secure Boot & 2024–2026 CA/DBX changes**: UefiSeven is unsigned by Microsoft's 3rd-Party UEFI CA, and `Microsoft Windows Production PCA 2011` itself was added to Microsoft's optional DBX certificate revocation list (`2024-02-01`, `CVE-2023-24932` BlackLotus), expired on **`2026-10-19/20`**, and is replaced by **`Windows UEFI CA 2023`** on modern firmware. **Disable Secure Boot when deploying Windows 7 with UefiSeven on UEFI Class 3.**

---

## 1. 迷思起源：媒體說法 vs. 一手查證真相

2022 年 10 月下旬，多家科技媒體與社群論壇相繼轉載「微軟在 2022 年 9 月的 **KB5017361** 更新中，悄悄幫 Windows 7 加入原生 UEFI Secure Boot 支援」的消息，甚至引發部分使用者誤以為 `UefiSeven` 等 UEFI Class 3 工具已「過時」（見上游 [`manatails/uefiseven#18`](https://github.com/manatails/uefiseven/issues/18)）。

將媒體說法逐一對照微軟官方檔案清單、MSRC 安全資料庫與二進位檔案實測，實際情況如下：

| 常見媒體說法（誤導點） | 一手資料與二進位實測真相 |
| :--- | :--- |
| 「KB5017361（2022/09）首度加入 Secure Boot 支援」 | **錯誤。** `KB5017361` 內的 `bootmgfw.efi`（`6.1.7601.26022`）實際建置於 **2022-07-07**，是 2022 年 7 月 **KB5015861 / KB5015862** 修補 `CVE-2022-30203` 的產物；`KB5017361` 只是累積更新將其一併打包。更早自 2019 年 SHA-2 轉移（`KB4474419`）起，微軟已開始用 `PCA 2011` 簽署後續更新檔。 |
| 「微軟替 Windows 7 實作了原生 Secure Boot」 | **過度解讀。** 檢驗整合 ESU 後的最新 `bootmgfw.efi` 與 `winload.efi` PE 結構，內部**完全沒有** Windows 8+ 的 Secure Boot 政策檢查程式碼。能通過韌體驗證，僅是因為簽署憑證從舊版 `Microsoft Windows Verification PCA`（SHA-1）換成了 UEFI `db` 預設信任的 `Microsoft Windows Production PCA 2011`（SHA-256）。 |
| 「打完 KB5017361 後，純 UEFI（Class 3）免用 UefiSeven 就能開機」 | **錯誤。** 官方 `5017361.csv` 內完全沒有 `vga.sys`、`vgapnp.sys`、`bootvid.dll`。純 UEFI Class 3（無 CSM、無 `INT 10h`）依然會卡死在四葉草 / *Starting Windows* 畫面。 |
| 「只要系統整合了 KB5017361，拿該 ISO 就能在 Secure Boot 下直接開機安裝」 | **不完整。** 多數離線整合流程只更新 `sources\install.wim`；若未同步替換光碟 `efisys.bin` 與 `sources\boot.wim` 裡的 2010 年 SP1 RTM 開機檔（無內嵌簽章或 SHA-1 簽章），安裝媒體在開機第一秒就會被 Secure Boot 攔截。 |
| 「只要開過一次就永遠相容現代主機板的安全啟動」 | **已過時（截至 2026 年）。** `Microsoft Windows Production PCA 2011` 已因 BlackLotus（`CVE-2023-24932`）列入選用 DBX 憑證吊銷，並於 **2026-10-19/20 到期**；套用完整 DBX 吊銷或僅預載 `Windows UEFI CA 2023` 的新主機板將直接拒載所有 Windows 7 體系的 `bootmgfw.efi`。 |

---

## 2. 一手證據一：微軟官方 `5017361.csv` 與 MSRC CVRF 時間軸

### 2.1 官方 `5017361.csv` 檔案清單解析

[KB5017361 官方支援頁面](https://support.microsoft.com/en-us/topic/september-13-2022-kb5017361-monthly-rollup-c16b9e15-2253-4b82-845a-d7e960c36eae)（2022-09-13，Windows 7 SP1 / Server 2008 R2 / Embedded Standard 7 / POSReady 7 ESU 每月品質彙總）所附之官方檔案清單 `5017361.csv`（共 12,646 列）中，與開機鏈及核心相關的項目如下：

| 檔案名稱 | 版本號 | 建置日期（UTC） | 檔案大小（bytes） | 備註 |
| :--- | :--- | :--- | ---: | :--- |
| `bootmgfw.efi` | `6.1.7601.26022` | `07-Jul-2022` | `741,680` | x64 標準版 |
| `bootmgr.efi` | `6.1.7601.26022` | `07-Jul-2022` | `738,608` | x64 標準版 |
| `bootmgfw.efi` | `6.2.7601.26022` | `07-Jul-2022` | `705,328` | Embedded（WES7 / POSReady 7 區段） |
| `bootmgr.efi` | `6.2.7601.26022` | `07-Jul-2022` | `701,744` | Embedded 區段 |
| `winload.efi` | `6.1.7601.26111` | `08-Aug-2022` | `714,008` | OS Loader |
| `winresume.efi` | `6.1.7601.26111` | `08-Aug-2022` | `630,032` | 休眠恢復載入器 |
| `ci.dll` | `6.1.7601.26017` | `03-Aug-2022` | `461,080` | Code Integrity |
| `ntoskrnl.exe` | `6.1.7601.26111` | `08-Aug-2022` | `5,553,952` | Windows 核心 |
| **`vga.sys` / `vgapnp.sys` / `bootvid.dll`** | **無（未包含）** | **—** | **—** | **`5017361.csv` 全文 0 筆** |

### 2.2 微軟 MSRC CVRF v3.0 漏洞紀錄對照

透過微軟官方 MSRC CVRF API（`https://api.msrc.microsoft.com/cvrf/v3.0/document/<YYYY-Mon>`）查詢 Windows 7 SP1 / Server 2008 R2 的 Boot Manager 相關更新脈絡：

1. **2019 年（`KB4474419`）**：微軟推動 Windows 7 SHA-2 程式碼簽署支援，逐步將系統更新二進位檔的簽章管線由 SHA-1（`Microsoft Windows Verification PCA`）切換至 SHA-256（`Microsoft Windows Production PCA 2011`），並在 2019 年 8–9 月修訂版中更新過 `bootmgfw.efi`（`6.1.7601.24382` / `24499`）。
2. **2022 年 7 月（`KB5015861` / `KB5015862`）**：修補 **`CVE-2022-30203`**（*Windows Boot Manager Security Feature Bypass Vulnerability*），官方 `FixedBuild` 即為 **`6.1.7601.26022`**——這正是兩個月後被打包進 `KB5017361` 的同一批 `bootmgfw.efi`。
3. **2022 年 9 月（`KB5017361` / `KB5017373`）**：MSRC 2022-Sep 紀錄中**沒有任何 UEFI / Secure Boot / Boot Manager 專屬 CVE**（僅含核心提權與 Schannel 漏洞修補，`CVE-2022-37964`、`CVE-2022-37956`、`CVE-2022-35833`），但因 Monthly Rollup 的累積特性而包含了 7 月建置的 `bootmgfw.efi` `6.1.7601.26022` 與 8 月建置的 `winload.efi` `6.1.7601.26111`。
4. **2023 年 1 月（`KB5022338` / `KB5022339`）**：修補 **`CVE-2023-21560`**（*Windows Boot Manager Security Feature Bypass Vulnerability*，BitLocker 繞過），`FixedBuild` 為 `6.1.7601.26321`。
5. **2025 年（`KB5062619` / `KB5062632`，僅 Server 2008 R2 ESU）**：針對 **`CVE-2023-24932`**（BlackLotus）提供 `6.1.7601.27820` 修補，但 Windows 7 體系與 Server 2008 R2 的開機檔均未遷移至 `Windows UEFI CA 2023`。

---

## 3. 一手證據二：Authenticode 簽章與 PE 結構實測

將「原版 Windows 7 SP1 RTM 啟動檔（`efisys.bin` / `boot.wim`）」與「已整合 KB5017361 及後續 ESU 更新（至 2024–2025 年版本）的 Windows 7 SP1 x64 `install.wim`」進行 Authenticode 簽章與 PE 二進位檢驗：

### 3.1 數位簽章對照

| 映像檔來源 / 檔案 | 檔案版本 | 簽章狀態與演算法 | 簽發 CA（Issuer） | UEFI Secure Boot `db` 結果 |
| :--- | :--- | :--- | :--- | :--- |
| RTM `efisys.bin` → `BOOTX64.EFI` | `6.1.7601.17514` | **無內嵌簽章（`NotSigned`）** | 無 | **必被拒絕** |
| RTM `boot.wim` → `bootmgfw.efi` / `winload.efi` | `6.1.7601.17514` | `Valid` / `sha1RSA` | `Microsoft Windows Verification PCA` | **必被拒絕**（此 CA 不在 UEFI `db`） |
| 整合 ESU 後 `install.wim` → `bootmgfw.efi` / `bootmgr.efi` | `6.1.7601.26022` ～ `6.1.7601.27515`+ | `Valid` / **`sha256RSA`** | **`Microsoft Windows Production PCA 2011`** | 舊 `db` 可通過；新機 / 吊銷後被拒（見第 6 節） |
| 整合 ESU 後 `install.wim` → `winload.efi` / `winresume.efi` / `ci.dll` / `ntoskrnl.exe` | `6.1.7601.26111` ～ `6.1.7601.28116`+ | `Valid` / **`sha256RSA`** | **`Microsoft Windows Production PCA 2011`** | 由 `bootmgfw.efi` 接續驗證 |
| 整合 ESU 後 `install.wim` → `bootvid.dll` | `6.1.7600.16385` (RTM) | `Valid` / `sha1RSA` | `Microsoft Windows Verification PCA` | 2009 年原版未更新 |
| 整合 ESU 後 `install.wim` → `vga.sys` / `vgapnp.sys` | `6.1.7600.16385` (RTM) | **無內嵌簽章**（僅依賴系統 `.cat`） | 無 | 2009 年原版未更新 |

> **安裝媒體盲點**：即使 `install.wim` 已經整合了 `KB5017361` 或更晚的 ESU 累積更新，只要光碟映像內的 `efisys.bin` 與 `sources\boot.wim` 仍停留在 SP1 RTM（`6.1.7601.17514`），在開啟 Secure Boot 的環境下連安裝程式都無法啟動。

### 3.2 PE 內部結構與 Secure Boot 程式碼檢查

對比 RTM（`6.1.7601.17514`）與最新 ESU（`6.1.7601.27515` / `6.1.7601.28116`）的 `bootmgfw.efi` 與 `winload.efi`：

- **PE 區段清單**（`bootmgfw.efi`）：`['.text', 'PAGER32C', 'PAGE', '.rdata', '.data', '.pdata', 'PAGER32R', 'INITDATA', 'PAGEDATA', '.rsrc', '.reloc']` — 不含現代 Boot Manager 的 `.sbat` 區段。
- **Secure Boot 識別符與 GUID 掃描**：
  - `SecureBoot`、`SetupMode`、`dbx`、`Vbs`、`Hvci`（ASCII 與 UTF-16LE）：**均為 `0` 筆**。
  - `EFI_IMAGE_SECURITY_DATABASE_GUID`（`d719b2cb-3d3a-4596-a3bc-dad00e67656f`）：**`0` 筆**。
  - `EFI_GLOBAL_VARIABLE` GUID（`8be4df61-93ca-11d2-aa0d-00e098032b8c`）：僅 `bootmgfw.efi` 有 `1` 筆（用於一般 UEFI 開機變數），`winload.efi` 為 **`0` 筆**。
- **工程意義**：Windows 7 的啟動器與核心從未實作 Windows 8+ 定義的完整 UEFI Secure Boot 信任鏈（例如讀取韌體 `SecureBoot` 變數傳遞給核心、強制封鎖 `testsigning` / `nointegritychecks` 與未簽署驅動載入策略）。所謂「KB5017361 支援 Secure Boot」，準確地說只是**「微軟用 `PCA 2011` 重簽後的 `bootmgfw.efi` 碰巧能通過 UEFI 韌體第一關的簽章比對」**。

---

## 4. 為什麼 KB5017361 無法取代 UefiSeven？

UEFI 韌體規範將平台分為兩類關鍵差異：

- **UEFI Class 2（具備 CSM / Legacy Video Option ROM）**：部分早期 Class 2 主機板或虛擬機在特定設定下仍保留可用的 Legacy `INT 10h` 視訊中斷。在此類環境中，整合了 `KB5017361` 或後續 ESU `bootmgfw.efi` 的 Windows 7 確實可能出現「開著 Secure Boot 仍能進桌面」的現象——這也是 2022 年社群截圖的來源。
- **UEFI Class 3（現代純 UEFI，完全移除 CSM）**：系統中不存在 Legacy Video BIOS，實模式中斷向量表 `0x0000:0x0040`（`INT 10h`）為全零。

由於 `KB5017361` 以及所有後續 ESU 更新**從未修改 `vga.sys`、`vgapnp.sys`、`bootvid.dll`**，在 UEFI Class 3 主機板上，即使 `bootmgfw.efi` 成功通過 Secure Boot 驗證並載入 `winload.efi` 與 `ntoskrnl.exe`，系統仍會在「正在啟動 Windows（四葉草 Logo）」階段因 `vga.sys` 呼叫無效的 `INT 10h` 而**永久卡死**。

因此，在純 UEFI Class 3 硬體上，若希望不針對特定顯卡逐一注入驅動、也不破壞 `sources\install.wim` 的原版完整性，通用解法仍是將 **UefiSeven**（於 `bootmgfw.efi` 執行前在 `0xC0000` 注入 FakeVESA `INT 10h` 模擬層）同時整合至安裝媒體的 Stage 1 UEFI 開機鏈（`efisys.bin` / `\efi\Boot\`）與 `sources\boot.wim` Index 2 的安裝後自動 ESP 修補流程（正如本專案所實作的 `--mode full`）。

---

## 5. 為什麼 UefiSeven 與原廠 Secure Boot 互斥？

在 `uefiseven-iso-integrator` 的啟動鏈中：

```text
UEFI Firmware ──► UefiSeven (BOOTX64.EFI / bootmgfw.efi) ──► Microsoft bootmgfw.original.efi ──► winload.efi
```

1. **第一關即會被韌體拒絕**：`UefiSeven` 是開源第三方 EFI 應用程式，**沒有** Microsoft 3rd-Party UEFI CA 的數位簽章。只要主機板啟用原廠 Secure Boot，UEFI 韌體會在執行 `UefiSeven` 之前直接報 `Secure Boot Violation` 並中止開機，根本不會進入後面的 `bootmgfw.original.efi`。
2. **進階使用者的唯一理論解法（自簽 Secure Boot）**：若非常堅持在 UEFI Class 3 上同時啟用 Secure Boot 與 `UefiSeven`，使用者必須在目標主機板的 BIOS 裡清除原廠金鑰進入 **Setup Mode**，自行建立個人 PK / KEK / db 金鑰，並以個人金鑰同時簽署 `UefiSeven`（必要時連同 `bootmgfw.original.efi`）後寫入 UEFI `db`（或自行整合已簽署之 Linux `shim` + MOK 註冊流程）。由於這需要逐機修改主機板 NVRAM 安全金鑰，**無法由通用安裝 ISO 全自動完成**。

---

## 6. 2024–2026 年的現實衝擊：BlackLotus、DBX 吊銷與 2011 CA 到期潮

許多 2022–2023 年撰寫的教學文章都沒有涵蓋 2024 至 2026 年間 Secure Boot 生態系的結構性劇變。查核微軟官方 [`microsoft/secureboot_objects`](https://github.com/microsoft/secureboot_objects) 倉庫中的最新 `PreSignedObjects/DBX/dbx_info_msft_latest.json`（截至 2026 年 9 月更新），可見三個直接衝擊 Windows 7 的事實：

1. **單檔雜湊黑名單尚未包含 Windows 7**：`dbx` 單檔雜湊列表主要針對 Windows 8、Windows 8.1 與 Windows 10 1507 的舊版 `bootmgfw.efi`；實測整合 ESU 後的 Windows 7 `bootmgfw.efi`（如 `6.1.7601.27515`，Authenticode SHA-256 `4E10244DA243AF6FA465F1350C875C199BEB126906305421BA73A2371C3BBAC5`）並不在單檔雜湊黑名單中。
2. **整張 `Microsoft Windows Production PCA 2011` 憑證已進入吊銷清單並於 2026 年到期**：
   - 微軟已於 **`2024-02-01`** 將整張 `CN = Microsoft Windows Production PCA 2011`（Thumbprint `580A6F4CC4E4B669B9EBDC1B2B3E087B80D0678D`）列入選用 DBX 憑證吊銷（原因：`CVE-2023-24932` BlackLotus）。
   - 該 CA 憑證已於 **`2026-10-19` / `2026-10-20`** 正式到期。
   - 微軟同時啟用了 Boot Manager 的 **SVN（Security Version Number）吊銷機制**（`EFI_BOOTMGR_DBXSVN_GUID`，截至 `2026-09-10` 已推進至 `SVN 12.0`）。
3. **Windows 7 永遠不會遷移至 `Windows UEFI CA 2023`**：所有新版 Windows 10/11 開機管理程式已改用 `Windows UEFI CA 2023` 簽署，但 Windows 7 體系的 `bootmgfw.efi` 始終停留在 `PCA 2011`。

### 現代硬體（2026 年起）實際行為矩陣

| 硬體 / 韌體狀態 | 整合 ESU（含 KB5017361+）之 Windows 7 `bootmgfw.efi`（無 UefiSeven） | 搭配 UefiSeven（原廠 Secure Boot 開啟） | 搭配 UefiSeven（**關閉 Secure Boot**） |
| :--- | :--- | :--- | :--- |
| **舊 UEFI Class 2**（`db` 含 PCA 2011、未套用 PCA 2011 吊銷、具 CSM/INT 10h） | 可能可啟動（多數韌體不檢查憑證過期日） | 被韌體攔截（UefiSeven 無微軟簽章） | **正常啟動**（UefiSeven 偵測到 INT 10h 自動旁路） |
| **UEFI Class 3**（無 CSM、`db` 含 PCA 2011、未吊銷） | 通過簽章後**卡死在四葉草 Logo**（`vga.sys` 無 INT 10h） | 被韌體攔截（UefiSeven 無微軟簽章） | **正常啟動**（本專案目標情境） |
| **現代主機板（已套用完整 BlackLotus DBX 吊銷 PCA 2011，或 2026+ 僅預載 2023 CA）** | **直接 Secure Boot Violation 無法啟動** | 被韌體攔截 | **正常啟動** |

---

## 7. 結論與本專案立場

1. **不要被「KB5017361 讓 Win7 支援 Secure Boot、不再需要 UefiSeven」的標題誤導**——它只是 2019–2022 年微軟改用 `PCA 2011`（SHA-256）簽署 ESU 更新檔的副產品，並未為 Windows 7 實作 Secure Boot 信任鏈，也完全沒有解決 UEFI Class 3 的 `vga.sys` / `INT 10h` 卡死問題。
2. 在 2026 年的現代硬體上，隨著 `PCA 2011` 憑證到期與 BlackLotus DBX 吊銷普及，依賴原廠 Secure Boot 啟動 Windows 7 只會越來越不可靠。
3. 本專案（`uefiseven-iso-integrator`）維持明確且唯一的標準前提：**部署於 UEFI Class 3 硬體時，必須關閉 UEFI Secure Boot**（除非進階使用者自行匯入自訂 Secure Boot 金鑰並自行簽署所有 EFI 元件）。

---

## 8. 參考來源與可自行複核的方法

讀者無須盲信任何二手報導，可用下列公開來源親自驗證本報告每一項數據：

- **微軟 KB5017361 官方頁面與檔案清單 CSV**：
  - https://support.microsoft.com/en-us/topic/september-13-2022-kb5017361-monthly-rollup-c16b9e15-2253-4b82-845a-d7e960c36eae
  - `https://download.microsoft.com/download/6/f/f/6ff96d09-1ecb-4c51-bcda-70aa60227616/5017361.csv`
- **微軟 MSRC CVRF v3.0 安全更新 API**：
  - `https://api.msrc.microsoft.com/cvrf/v3.0/document/2022-Jul`（驗證 `CVE-2022-30203` → `KB5015861` / `KB5015862`，`FixedBuild: 6.1.7601.26022`）
  - `https://api.msrc.microsoft.com/cvrf/v3.0/document/2022-Sep`（驗證 `KB5017361` 無 UEFI / Boot Manager CVE）
  - `https://api.msrc.microsoft.com/cvrf/v3.0/document/2023-Jan`（`CVE-2023-21560`）
  - `https://api.msrc.microsoft.com/cvrf/v3.0/document/2023-May`（`CVE-2023-24932`）
- **微軟官方 Secure Boot 憑證與 DBX 倉庫**：
  - https://github.com/microsoft/secureboot_objects（檢視 `PreSignedObjects/DBX/dbx_info_msft_latest.json` 中的 `certificates` 與 `svns` 節點）
- **上游社群討論**：
  - https://github.com/manatails/uefiseven/issues/18
  - https://github.com/manatails/uefiseven/issues/54
- **自行檢驗任何 Windows 7 映像檔內的啟動檔簽章（Windows PowerShell）**：
  ```powershell
  Get-AuthenticodeSignature .\bootmgfw.efi | Format-List Status, SignerCertificate
  (Get-Item .\bootmgfw.efi).VersionInfo.FileVersion
  (Get-AppLockerFileInformation -Path .\bootmgfw.efi).Hash.HashDataString
  ```
