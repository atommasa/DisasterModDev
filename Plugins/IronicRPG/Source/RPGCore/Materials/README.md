# 共用 Material Instance 參數覆寫

`FMaterialParameterOverrides` 位於 RPGCore，AppearanceAsset、DialogueTransitionStyle 及 Fade 節點都使用它。RPGEditor 只註冊一套通用的 Property Type Customization；其他類別不需再建立專屬參數面板。

## 新增可編輯欄位

在自己的 UCLASS／USTRUCT 中設定材質來源及覆寫欄位：

```cpp
#include "Materials/MaterialParameterOverrides.h"

UPROPERTY(EditAnywhere)
TSoftObjectPtr<UMaterialInterface> Material;

UPROPERTY(EditAnywhere, meta=(MaterialSource="Material"))
FMaterialParameterOverrides Parameters;
```

材質來源也可以是 `TObjectPtr<UMaterialInterface>`。`MaterialSource` 是反射欄位路徑：先從覆寫欄位所在的 struct 尋找，找不到再從選取的 UObject 尋找，可跨巢狀 struct 與物件引用。需以相同拼字指定實際欄位名稱，不會依照類別名稱猜測來源。

可選擇另一份覆寫作為繼承層，例如 Fade 節點：

```cpp
UPROPERTY(EditAnywhere,
    meta=(MaterialSource="StyleOverride.Appearance.Material", MaterialParameterDefaults="StyleOverride.Appearance.Parameters"))
FMaterialParameterOverrides ParameterOverrides;
```

這兩個 metadata 只負責 Editor 的清單、初值與顯示；Runtime 仍由呼叫端明確選擇來源並合併資料。不指定 metadata 或來源為空時，保留可手動編輯的 Scalar／Vector／Texture 陣列。只支援一次編輯一個資料來源，不會把多選的不同材質預設混在一起。

## Editor 操作

- 自動列出來源 Material／MI 及其繼承鏈的 Scalar、Vector、Texture 參數。不勾選時顯示目前繼承值；勾選初值先取可選 defaults 層，否則取來源 MI。
- 只保存明確覆寫；取消勾選或 Reset 刪除該筆值。開啟面板不會把來源預設全部複製入資產。勾選與數值編輯支援 Undo／Redo。
- 材質來源／defaults 引用改變、相關物件 Undo／Redo 後延後重建面板；修改外部材質圖後也可按 Refresh Parameters。
- 參數以 FMaterialParameterInfo 的 Name／Association／Index 識別。換來源時相容值保留，失效／改名／改型者顯示 Unavailable，可明確移除。
- Static Switch／Static Component Mask 需要來源 MI 變體；其他不支援的參數型別會提示為 source-only。沒有任何保留參數名稱，Coverage 也是普通 Scalar。

## Runtime

來源材質與明確覆寫貼圖載入後，建立自己的 Transient MID：

```cpp
FString Error;
UMaterialInstanceDynamic* Instance = Parameters.CreateDynamicMaterial(this, Material.Get(), Error);
if (!Instance)
{
    // Handle the diagnostic before applying any presentation changes.
    return;
}
```

CreateDynamicMaterial 先驗證再建立，不改寫來源 Material／MI。Validate 檢查來源已載入、未知／重複／改型的參數、非有限 Scalar／Vector、未載入的貼圖及可辨識的貼圖維度不相容。明確空貼圖允許沿引擎的 null texture 行為。

需要合併時，先各別 Validate 兩層，再以 `Effective.MergeOverrides(HigherPriority)` 合併；相同完整身分由傳入值優先，不同 Global／Layer／Blend 身分各自保留。合併後仍由 CreateDynamicMaterial 作最終驗證，避免把錯誤低優先資料悄悄隱藏。

`ApplyTo` 可將已驗證資料套至既有 MID；它不自動 Reset MID 上其他舊值，替換整套外觀時應建立新的 MID。

Texture 使用軟引用。`GatherResourcePaths` 列出明確覆寫的貼圖，呼叫端另行列舉自己的材質來源，並選擇載入政策：Appearance 繼續透過既有 bundle／非同步請求載入；ScreenTransition 在建立轉場前載入所需貼圖，並持有至 MID 接手。共用 struct 不啟動隱藏的非同步工作、不持有 World，也不接管資產或角色存檔。

## 既有資料相容

原 Appearance 的 Scalar／Vector／Texture 平鋪陣列在載入時搬入 `Parameters`；已存在的新資料優先。原 ScreenTransitionParameters 與兩邊舊參數 struct 名稱以 Core Redirect 轉至共用型別，原硬貼圖引用沿 UE tagged property conversion 轉成軟路徑。

舊 Scalars／Vectors／Textures Map 保留 deprecated Blueprint 相容，載入時轉陣列；Runtime helper 亦自動正規化副本，呼叫端不必手動遷移。舊版 cooked／unversioned binary 不因此保證跨版本直接相容，發行時仍需重新 Cook。
