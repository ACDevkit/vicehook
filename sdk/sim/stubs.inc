// Made by tools/simgen.py from sdk/abi/exports.txt: do not edit. Every export the simulator doesn't run itself:
// it does nothing and gives 0, FALSE or null, and the transcript says it was called.

VH_API BOOL nativeExists(uint64_t id) { simCalled("nativeExists"); return {}; }
VH_API void blockGameInput(uint32_t what) { simCalled("blockGameInput"); }
VH_API void blockGameKey(int vk) { simCalled("blockGameKey"); }
VH_API int keyToText(DWORD vk, char* out, int cap) { simCalled("keyToText"); return {}; }
VH_API BOOL getPadState(VhPad* out) { simCalled("getPadState"); return {}; }
VH_API int getPadKind() { simCalled("getPadKind"); return {}; }
VH_API BOOL getMouseState(VhMouse* out) { simCalled("getMouseState"); return {}; }
VH_API float getTextWidth(const char* utf8, float size) { simCalled("getTextWidth"); return {}; }
VH_API int createTexture(const char* utf8Path) { simCalled("createTexture"); return {}; }
VH_API void drawImage(int texture, float x, float y, float w, float h, float opacity) { simCalled("drawImage"); }
VH_API int createTextureFromPixels(const uint32_t* bgra, int width, int height) { simCalled("createTextureFromPixels"); return {}; }
VH_API BOOL setTexturePixels(int texture, const uint32_t* bgra, int width, int height) { simCalled("setTexturePixels"); return {}; }
VH_API void drawTextFont(const char* utf8, float x, float y, float size, uint32_t rgba, int align, int font) { simCalled("drawTextFont"); }
VH_API void drawPoly(const float* xy, int n, uint32_t rgba) { simCalled("drawPoly"); }
VH_API void drawLine(float x1, float y1, float x2, float y2, float width, uint32_t rgba) { simCalled("drawLine"); }
VH_API void beginMask(const uint8_t* alpha, int w, int h) { simCalled("beginMask"); }
VH_API void endMask() { simCalled("endMask"); }
VH_API void drawImageAdd(int texture, float x, float y, float w, float h, uint32_t tint) { simCalled("drawImageAdd"); }
VH_API void preloadTextures(const int* ids, int n) { simCalled("preloadTextures"); }
VH_API void releaseTexture(int texture) { simCalled("releaseTexture"); }
VH_API int createFont(const char* utf8PathOrFamily, int weight, BOOL italic) { simCalled("createFont"); return {}; }
VH_API float getTextWidthFont(const char* utf8, float size, int font) { simCalled("getTextWidthFont"); return {}; }
VH_API BOOL getImageInfo(int texture, int* width, int* height, int* frames, int* durationMs) { simCalled("getImageInfo"); return {}; }
VH_API void drawImageFrame(int texture, int frame, float x, float y, float w, float h, float opacity) { simCalled("drawImageFrame"); }
VH_API void drawImagePart(int texture, float sx, float sy, float sw, float sh, float x, float y, float w, float h, float opacity) { simCalled("drawImagePart"); }
VH_API int gameAtlas(int* texture, int* width, int* height, float* em) { simCalled("gameAtlas"); return {}; }
VH_API int gameAtlasError(char* out, int cap) { simCalled("gameAtlasError"); return {}; }
VH_API BOOL gameAtlasFont(int index, char* name, int cap, float* ascent, float* descent) { simCalled("gameAtlasFont"); return {}; }
VH_API BOOL gameAtlasGlyph(const char* font, uint32_t code, VhAtlasPlace* out) { simCalled("gameAtlasGlyph"); return {}; }
VH_API BOOL gameAtlasIcon(const char* name, VhAtlasPlace* out) { simCalled("gameAtlasIcon"); return {}; }
VH_API BOOL gameAtlasIconName(int index, char* name, int cap) { simCalled("gameAtlasIconName"); return {}; }
VH_API int gameAtlasAt(const char* font, float em, int* texture, int* width, int* height) { simCalled("gameAtlasAt"); return {}; }
VH_API int gameAtlasAtError(const char* font, float em, char* out, int cap) { simCalled("gameAtlasAtError"); return {}; }
VH_API BOOL gameAtlasAtGlyph(const char* atlasFont, float em, const char* font, uint32_t code, VhAtlasPlace* out) { simCalled("gameAtlasAtGlyph"); return {}; }
VH_API BOOL gameAtlasAtIcon(float em, const char* name, VhAtlasPlace* out) { simCalled("gameAtlasAtIcon"); return {}; }
VH_API int gameAtlasSdf(const char* font, int* texture, int* width, int* height, float* em, float* spread) { simCalled("gameAtlasSdf"); return {}; }
VH_API int gameAtlasSdfError(const char* font, char* out, int cap) { simCalled("gameAtlasSdfError"); return {}; }
VH_API BOOL gameAtlasSdfGlyph(const char* atlasFont, const char* font, uint32_t code, VhAtlasPlace* out) { simCalled("gameAtlasSdfGlyph"); return {}; }
VH_API void drawImagePartSdf(int texture, float sx, float sy, float sw, float sh, float x, float y, float w, float h, uint32_t rgba, float spread) { simCalled("drawImagePartSdf"); }
VH_API int textStyleCreate(const VhTextStyle* style) { simCalled("textStyleCreate"); return {}; }
VH_API void drawTextStyled(const char* utf8, float x, float y, float w, float h, int style) { simCalled("drawTextStyled"); }
VH_API void drawGameText(const char* font, const char* utf8, float x, float y, float w, float h, int style) { simCalled("drawGameText"); }
VH_API int layerBegin(int layer) { simCalled("layerBegin"); return {}; }
VH_API void layerEnd() { simCalled("layerEnd"); }
VH_API void layerDraw(int layer, float dx, float dy) { simCalled("layerDraw"); }
VH_API void layerFree(int layer) { simCalled("layerFree"); }
VH_API void drawBlur(float x, float y, float w, float h, float strength, uint32_t tint) { simCalled("drawBlur"); }
VH_API void drawGradient(float x, float y, float w, float h, uint32_t from, uint32_t to, int across, float radius, float line) { simCalled("drawGradient"); }
VH_API void clipBegin(float x, float y, float w, float h) { simCalled("clipBegin"); }
VH_API void clipEnd() { simCalled("clipEnd"); }
VH_API int catalogGet(const char* kind, char* out, int cap) { simCalled("catalogGet"); return {}; }
VH_API int catalogGetError(char* out, int cap) { simCalled("catalogGetError"); return {}; }
VH_API int vehicleModFits(Vehicle vehicle, uint32_t part) { simCalled("vehicleModFits"); return {}; }
VH_API BOOL vehiclePartValue(uint32_t part, uint32_t field, float* out) { simCalled("vehiclePartValue"); return {}; }
VH_API int thumbGet(const char* kind, const char* key, int size) { simCalled("thumbGet"); return {}; }
VH_API int thumbGetError(char* out, int cap) { simCalled("thumbGetError"); return {}; }
VH_API BOOL vehicleHandlingSet(Vehicle vehicle, uint32_t field, float value) { simCalled("vehicleHandlingSet"); return {}; }
VH_API BOOL vehicleHandlingGet(Vehicle vehicle, uint32_t field, float* out) { simCalled("vehicleHandlingGet"); return {}; }
VH_API void vehicleHandlingReset(Vehicle vehicle) { simCalled("vehicleHandlingReset"); }
VH_API BOOL pedBoneRotationSet(Ped ped, int boneTag, float x, float y, float z) { simCalled("pedBoneRotationSet"); return {}; }
VH_API void pedBoneRotationClear(Ped ped, int boneTag) { simCalled("pedBoneRotationClear"); }
VH_API BOOL spawnObject(uint64_t modelKey, Vector3 pos, Object* out) { simCalled("spawnObject"); return {}; }
VH_API BOOL spawnVehicle(uint64_t modelKey, Vector3 pos, float heading, Vehicle* out) { simCalled("spawnVehicle"); return {}; }
VH_API BOOL spawnPed(uint64_t modelKey, Vector3 pos, float heading, Ped* out) { simCalled("spawnPed"); return {}; }
VH_API int mapMarkerAdd(Vector3 pos, uint32_t style) { simCalled("mapMarkerAdd"); return {}; }
VH_API int mapMarkerAddForEntity(Entity entity, uint32_t style) { simCalled("mapMarkerAddForEntity"); return {}; }
VH_API BOOL mapMarkerMove(int id, Vector3 pos) { simCalled("mapMarkerMove"); return {}; }
VH_API BOOL mapMarkerRemove(int id) { simCalled("mapMarkerRemove"); return {}; }
VH_API BOOL mapMarkerName(int id, uint32_t label) { simCalled("mapMarkerName"); return {}; }
VH_API BOOL mapMarkerSprite(int id, uint32_t sprite) { simCalled("mapMarkerSprite"); return {}; }
VH_API BOOL mapMarkerColour(int id, uint32_t colour) { simCalled("mapMarkerColour"); return {}; }
VH_API BOOL mapMarkerScale(int id, float scale) { simCalled("mapMarkerScale"); return {}; }
VH_API BOOL mapMarkerInfo(int id, VhMarkerInfo* out) { simCalled("mapMarkerInfo"); return {}; }
VH_API int pictureDictionaryLoad(const char* dictionary) { simCalled("pictureDictionaryLoad"); return {}; }
VH_API uint32_t mapSpriteAdd(const char* dictionary, const char* texture) { simCalled("mapSpriteAdd"); return {}; }
VH_API BOOL mapSpriteSwap(uint32_t sprite, const char* dictionary, const char* texture) { simCalled("mapSpriteSwap"); return {}; }
VH_API void mapSpriteRestore(uint32_t sprite) { simCalled("mapSpriteRestore"); }
VH_API BOOL uiPictureSwap(uint64_t key, const char* dictionary, const char* texture) { simCalled("uiPictureSwap"); return {}; }
VH_API void uiPictureRestore(uint64_t key) { simCalled("uiPictureRestore"); }
VH_API BOOL giveWeapon(Ped ped, uint32_t weaponKey) { simCalled("giveWeapon"); return {}; }
VH_API BOOL giveItem(Ped ped, uint32_t itemKey, int count) { simCalled("giveItem"); return {}; }
VH_API int itemCount(Ped ped, uint32_t itemKey) { simCalled("itemCount"); return {}; }
VH_API uint32_t itemAwardGrant(uint32_t award) { simCalled("itemAwardGrant"); return {}; }
VH_API BOOL shopItemAdd(uint32_t shop, uint32_t item, uint32_t category) { simCalled("shopItemAdd"); return {}; }
VH_API BOOL shopItemRemove(uint32_t shop, uint32_t item, uint32_t category) { simCalled("shopItemRemove"); return {}; }
VH_API int shopItems(uint32_t shop, uint32_t* out, int cap) { simCalled("shopItems"); return {}; }
VH_API int streamFiles(uint32_t type, VhStreamFile* out, int cap) { simCalled("streamFiles"); return {}; }
VH_API int worldGetAll(int kind, Entity* out, int cap) { simCalled("worldGetAll"); return {}; }
VH_API BOOL poolCapacity(int kind, int* used, int* max) { simCalled("poolCapacity"); return {}; }
VH_API BOOL scriptSpawnCount(int kind, int* count, int* limit) { simCalled("scriptSpawnCount"); return {}; }
VH_API int scriptSpawnCounts(VhScriptSpawns* out, int cap) { simCalled("scriptSpawnCounts"); return {}; }
VH_API uint32_t radioStationAdd(const char* id, const char* name, const wchar_t* folder) { simCalled("radioStationAdd"); return {}; }
VH_API BOOL radioStationRemove(uint32_t station) { simCalled("radioStationRemove"); return {}; }
VH_API BOOL radioStationIcon(uint32_t station, uint64_t icon) { simCalled("radioStationIcon"); return {}; }
VH_API BOOL radioStationTune(uint32_t station) { simCalled("radioStationTune"); return {}; }
VH_API uint32_t radioStationNow() { simCalled("radioStationNow"); return {}; }
VH_API BOOL vehiclePlateGet(Vehicle v, char* out, int cap) { simCalled("vehiclePlateGet"); return {}; }
VH_API BOOL vehiclePlateSet(Vehicle v, const char* text) { simCalled("vehiclePlateSet"); return {}; }
VH_API int updatesState() { simCalled("updatesState"); return {}; }
VH_API void updatesAnswer(BOOL yes) { simCalled("updatesAnswer"); }
VH_API BOOL updatesCheck() { simCalled("updatesCheck"); return {}; }
VH_API int updatesStatus(int* requests) { simCalled("updatesStatus"); return {}; }
VH_API int updatesList(VhUpdate* out, int cap) { simCalled("updatesList"); return {}; }
VH_API BOOL spawnPedOutfit(uint64_t modelKey, Vector3 pos, float heading, uint32_t outfit, Ped* out) { simCalled("spawnPedOutfit"); return {}; }
VH_API BOOL hudObjective(const char* text, int ms) { simCalled("hudObjective"); return {}; }
VH_API BOOL hudObjectiveClear() { simCalled("hudObjectiveClear"); return {}; }
VH_API int hudObjectiveGet(char* out, int cap) { simCalled("hudObjectiveGet"); return {}; }
VH_API int hudHint(const char* title, const char* body, float seconds) { simCalled("hudHint"); return {}; }
VH_API void hudHintClear(int id) { simCalled("hudHintClear"); }
VH_API int hudMessageStatus(int id) { simCalled("hudMessageStatus"); return {}; }
VH_API uint32_t hudSubtitle(const char* text, int ms) { simCalled("hudSubtitle"); return {}; }
VH_API BOOL hudSubtitleClear(uint32_t handle) { simCalled("hudSubtitleClear"); return {}; }
VH_API int hudSubtitleCount() { simCalled("hudSubtitleCount"); return {}; }
VH_API int hudNotice(int kind, const char* text, float seconds) { simCalled("hudNotice"); return {}; }
VH_API void hudNoticeClear(int kind, int id) { simCalled("hudNoticeClear"); }
VH_API int hudPrompt(const char* text) { simCalled("hudPrompt"); return {}; }
VH_API int hudPromptFor(const char* text, uint32_t controlAction) { simCalled("hudPromptFor"); return {}; }
VH_API BOOL hudPromptPressed(int handle) { simCalled("hudPromptPressed"); return {}; }
VH_API BOOL hudPromptShown(int handle) { simCalled("hudPromptShown"); return {}; }
VH_API void hudPromptDelete(int handle) { simCalled("hudPromptDelete"); }
VH_API BOOL textLabelSet(uint32_t label, const char* text) { simCalled("textLabelSet"); return {}; }
VH_API void textLabelClear(uint32_t label) { simCalled("textLabelClear"); }
VH_API int textLabelGet(uint32_t label, char* out, int cap) { simCalled("textLabelGet"); return {}; }
VH_API int textureSwapAdd(const char* store, uint64_t offset, uint32_t storedSize, uint32_t size, const void* bytes) { simCalled("textureSwapAdd"); return {}; }
VH_API BOOL textureSwapRemove(int id) { simCalled("textureSwapRemove"); return {}; }
VH_API int textureReplace(const char* store, uint64_t key, const char* png) { simCalled("textureReplace"); return {}; }
VH_API int textureSwapReads(int id) { simCalled("textureSwapReads"); return {}; }
VH_API BOOL gameImageSet(void* base, uint64_t size) { simCalled("gameImageSet"); return {}; }
VH_API uint32_t outfitSave(Ped ped) { simCalled("outfitSave"); return {}; }
VH_API BOOL outfitApply(Ped ped, uint32_t outfit) { simCalled("outfitApply"); return {}; }
VH_API void outfitRelease(uint32_t outfit) { simCalled("outfitRelease"); }
VH_API int pedsDressed(Ped* out, int cap) { simCalled("pedsDressed"); return {}; }
VH_API BOOL timecycleSet(uint32_t modifier, float strength) { simCalled("timecycleSet"); return {}; }
VH_API void timecycleClear() { simCalled("timecycleClear"); }
VH_API BOOL timecycleVarGet(uint32_t var, float* value) { simCalled("timecycleVarGet"); return {}; }
VH_API BOOL timecycleVarSet(uint32_t var, float value) { simCalled("timecycleVarSet"); return {}; }
VH_API void timecycleVarClear(uint32_t var) { simCalled("timecycleVarClear"); }
VH_API int64_t moneyGet(int which) { simCalled("moneyGet"); return {}; }
VH_API BOOL moneyAdd(int which, int64_t amount) { simCalled("moneyAdd"); return {}; }
VH_API int getVehicleParts(Vehicle vehicle, uint32_t* out, int cap) { simCalled("getVehicleParts"); return {}; }
VH_API BOOL addVehiclePart(Vehicle vehicle, uint32_t part) { simCalled("addVehiclePart"); return {}; }
VH_API BOOL removeVehiclePart(Vehicle vehicle, uint32_t part) { simCalled("removeVehiclePart"); return {}; }
VH_API BOOL paintNearest(int slot, uint32_t rgb, uint32_t* part, uint32_t* colour, float* distance) { simCalled("paintNearest"); return {}; }
VH_API BOOL vehiclePaintNearest(Vehicle vehicle, int slot, uint32_t rgb, uint32_t* part, uint32_t* colour, float* distance) { simCalled("vehiclePaintNearest"); return {}; }
VH_API BOOL addStoryCash() { simCalled("addStoryCash"); return {}; }
VH_API int flowRun(const char* line, char* out, int cap) { simCalled("flowRun"); return {}; }
VH_API BOOL getFlowState(VhFlow* out) { simCalled("getFlowState"); return {}; }
VH_API BOOL setFlowRunning(BOOL run) { simCalled("setFlowRunning"); return {}; }
VH_API int getFlowActiveNodes(uint32_t* out, int cap) { simCalled("getFlowActiveNodes"); return {}; }
VH_API int eventSubscribe(HMODULE module, const char* name, VhEventHandler handler, void* ctx) { simCalled("eventSubscribe"); return {}; }
VH_API BOOL eventUnsubscribe(int id) { simCalled("eventUnsubscribe"); return {}; }
VH_API BOOL eventEmit(const char* name, const char* json) { simCalled("eventEmit"); return {}; }
VH_API BOOL menuPageOpen(int page) { simCalled("menuPageOpen"); return {}; }
VH_API uint32_t menuRegistryVersion() { simCalled("menuRegistryVersion"); return {}; }
VH_API int menuPageList(int* ids, int cap) { simCalled("menuPageList"); return {}; }
VH_API int menuPageInfo(int page, char* title, int cap) { simCalled("menuPageInfo"); return {}; }
VH_API int menuItemInfo(int page, int item, VhMenuItem* out, char* label, int labelCap, char* options, int optionsCap) { simCalled("menuItemInfo"); return {}; }
VH_API BOOL menuItemUse(int page, int item, int value) { simCalled("menuItemUse"); return {}; }
VH_API int menuTakeOpen() { simCalled("menuTakeOpen"); return {}; }
VH_API uint32_t holdGameSaves(DWORD ms) { simCalled("holdGameSaves"); return {}; }
VH_API void dropHeldSaves(uint32_t bits) { simCalled("dropHeldSaves"); }
VH_API int autosaveRunning() { simCalled("autosaveRunning"); return {}; }
VH_API BOOL nativeWatch(uint64_t id, NativeWatcher watcher) { simCalled("nativeWatch"); return {}; }
VH_API int scriptList(uint32_t* ids, uint32_t* hashes, int cap) { simCalled("scriptList"); return {}; }
VH_API void* scriptStatics(uint32_t threadId, uint32_t module) { simCalled("scriptStatics"); return {}; }
VH_API BOOL scriptFunctionCall(uint32_t program, uint32_t offset, const uint64_t* args, int argc, uint64_t* ret, int retc) { simCalled("scriptFunctionCall"); return {}; }
VH_API BOOL scriptNativeAs(uint32_t threadId, uint64_t native, const uint64_t* args, int argc, uint64_t* ret, int retc) { simCalled("scriptNativeAs"); return {}; }
VH_API BOOL phoneAppAdd(uint32_t id, uint64_t icon) { simCalled("phoneAppAdd"); return {}; }
VH_API BOOL phoneAppRemove(uint32_t id) { simCalled("phoneAppRemove"); return {}; }
VH_API int phoneAppShown(uint32_t id) { simCalled("phoneAppShown"); return {}; }
VH_API int phoneHomeApps(uint32_t* out, int cap) { simCalled("phoneHomeApps"); return {}; }
VH_API int phoneHomeStatus(uint32_t* ids, uint32_t* flags, int cap) { simCalled("phoneHomeStatus"); return {}; }
VH_API uint32_t phoneFocusedApp() { simCalled("phoneFocusedApp"); return {}; }
VH_API BOOL phoneScreenShow(int layer) { simCalled("phoneScreenShow"); return {}; }
VH_API BOOL phoneScreenOpen() { simCalled("phoneScreenOpen"); return {}; }
VH_API int audioPlay(const wchar_t* path, float volume, BOOL loop) { simCalled("audioPlay"); return {}; }
VH_API int audioPlayAt(const wchar_t* path, Vector3 pos, float range, float volume, BOOL loop) { simCalled("audioPlayAt"); return {}; }
VH_API int audioError(char* out, int cap) { simCalled("audioError"); return {}; }
VH_API BOOL audioStop(int id) { simCalled("audioStop"); return {}; }
VH_API BOOL audioVolume(int id, float volume) { simCalled("audioVolume"); return {}; }
VH_API int audioPlaying(int id) { simCalled("audioPlaying"); return {}; }
VH_API BOOL audioState(int id, uint64_t* samplesPlayed, float* volume) { simCalled("audioState"); return {}; }
VH_API BOOL audioMove(int id, Vector3 pos) { simCalled("audioMove"); return {}; }
VH_API int presentRegister(VhPresentFn fn, void* ctx) { simCalled("presentRegister"); return {}; }
VH_API BOOL presentUnregister(int id) { simCalled("presentUnregister"); return {}; }
VH_API BOOL presentSeen() { simCalled("presentSeen"); return {}; }
VH_API int captureScreen(const char* utf8Path, BOOL overlay) { simCalled("captureScreen"); return {}; }
VH_API int captureScreenState(int id) { simCalled("captureScreenState"); return {}; }
VH_API uint32_t getGameVersion() { simCalled("getGameVersion"); return {}; }
VH_API int getGameBuildName(char* out, int cap) { simCalled("getGameBuildName"); return {}; }
VH_API bool gameStoryKnown() { simCalled("gameStoryKnown"); return {}; }
VH_API int getHookFeature(const char* name) { simCalled("getHookFeature"); return {}; }
VH_API void* getGameBase() { simCalled("getGameBase"); return {}; }
VH_API BOOL memRead(const void* address, void* out, size_t size) { simCalled("memRead"); return {}; }
VH_API BOOL memWrite(void* address, const void* in, size_t size) { simCalled("memWrite"); return {}; }
VH_API int hookInstall(HMODULE module, void* target, void* detour, void** original, const void* expected, int expectedSize) { simCalled("hookInstall"); return {}; }
VH_API BOOL hookRemove(int id) { simCalled("hookRemove"); return {}; }
VH_API void* patternFind(const char* pattern, int* count) { simCalled("patternFind"); return {}; }
VH_API void* getGameImage(size_t* size) { simCalled("getGameImage"); return {}; }
VH_API void* gameFn(const char* name) { simCalled("gameFn"); return {}; }
VH_API int gameFieldInfo(const char* name, char* out, int cap) { simCalled("gameFieldInfo"); return {}; }
VH_API BOOL gameFieldGet(Entity e, const char* name, double* value) { simCalled("gameFieldGet"); return {}; }
VH_API BOOL gameFieldSet(Entity e, const char* name, double value) { simCalled("gameFieldSet"); return {}; }
VH_API int inputClaim(HMODULE module, const char* owner, const int* keys, int count, const char* label) { simCalled("inputClaim"); return {}; }
VH_API void inputRelease(int id) { simCalled("inputRelease"); }
VH_API int inputConflicts(int id, char* out, int cap) { simCalled("inputConflicts"); return {}; }
VH_API int inputClaimsText(char* out, int cap) { simCalled("inputClaimsText"); return {}; }
VH_API int inputOwnerPush(HMODULE module, const char* name, uint32_t block) { simCalled("inputOwnerPush"); return {}; }
VH_API BOOL inputOwnerPop(int id) { simCalled("inputOwnerPop"); return {}; }
VH_API BOOL inputOwnerIsTop(int id) { simCalled("inputOwnerIsTop"); return {}; }
VH_API int inputOwnerTop(char* name, int cap) { simCalled("inputOwnerTop"); return {}; }
VH_API BOOL entityOwnerSet(Entity entity, const char* owner) { simCalled("entityOwnerSet"); return {}; }
VH_API int entityOwnerGet(Entity entity, char* out, int cap) { simCalled("entityOwnerGet"); return {}; }
VH_API int entitiesOwnedBy(const char* owner, Entity* out, int cap) { simCalled("entitiesOwnedBy"); return {}; }
VH_API int getNativeCount() { simCalled("getNativeCount"); return {}; }
VH_API int getLayerName(char* out, int cap) { simCalled("getLayerName"); return {}; }
VH_API int getLogPath(char* out, int cap) { simCalled("getLogPath"); return {}; }
VH_API int getPatterns(char* out, int cap) { simCalled("getPatterns"); return {}; }
VH_API void pluginsReload() { simCalled("pluginsReload"); }
VH_API int getPluginCount() { simCalled("getPluginCount"); return {}; }
VH_API float getPluginTime(int index, float* most) { simCalled("getPluginTime"); return {}; }
VH_API int getPluginNeeds(int index, char* out, int cap) { simCalled("getPluginNeeds"); return {}; }
VH_API int getPluginInfo(int index, char* name, int cap, uint32_t* error) { simCalled("getPluginInfo"); return {}; }
VH_API int getHookBuild(char* out, int cap) { simCalled("getHookBuild"); return {}; }
VH_API BOOL supportBundle(char* outPath, int cap) { simCalled("supportBundle"); return {}; }
VH_API int getHookKey(int which) { simCalled("getHookKey"); return {}; }
VH_API BOOL setHookKey(int which, int vk) { simCalled("setHookKey"); return {}; }
VH_API void requestPluginReload() { simCalled("requestPluginReload"); }
VH_API void setPerfLog(BOOL on) { simCalled("setPerfLog"); }
VH_API BOOL gameInView() { simCalled("gameInView"); return {}; }
VH_API int rpfModInstall(const char* utf8Path) { simCalled("rpfModInstall"); return {}; }
VH_API int rpfModUninstall(const char* utf8Name) { simCalled("rpfModUninstall"); return {}; }
VH_API int rpfModList() { simCalled("rpfModList"); return {}; }
VH_API int rpfModJobState(int job) { simCalled("rpfModJobState"); return {}; }
VH_API int rpfModJobOutput(int job, char* out, int cap) { simCalled("rpfModJobOutput"); return {}; }
VH_API int rpfModInfo(char* out, int cap) { simCalled("rpfModInfo"); return {}; }
