// SKConsole: Right Shift opens an in-game window (drawn by SKSE Menu Framework).
#include <RE/Skyrim.h>
#include <SKSE/SKSE.h>

#include "SKSEMenuFramework.h"

#include <algorithm>
#include <cctype>
#include <format>
#include <string>
#include <vector>

namespace ui = ImGuiMCP;

namespace
{
	MENU_WINDOW        g_window = nullptr;
	RE::ObjectRefHandle g_crosshair;  // what the player is aiming at
	RE::ObjectRefHandle g_merchant;   // captured when the window opens

	RE::PlayerCharacter* Player() { return RE::PlayerCharacter::GetSingleton(); }

	// Widgets are drawn on the render thread; every game change goes through the main thread.
	template <class F>
	void Run(F&& a_task)
	{
		SKSE::GetTaskInterface()->AddTask(std::forward<F>(a_task));
	}

	float Value(RE::ActorValue a_value) { return Player()->AsActorValueOwner()->GetActorValue(a_value); }

	void AddCarryWeight(float a_amount)
	{
		Player()->AsActorValueOwner()->ModActorValue(RE::ActorValue::kCarryWeight, a_amount);
	}

	void SetSpeed(float a_value)
	{
		Player()->AsActorValueOwner()->SetActorValue(RE::ActorValue::kSpeedMult, std::clamp(a_value, 50.0f, 300.0f));
		// The game only re-reads SpeedMult after carry weight changes.
		AddCarryWeight(0.1f);
		AddCarryWeight(-0.1f);
	}

	void Console(const char* a_command)
	{
		const auto factory = RE::IFormFactory::GetConcreteFormFactoryByType<RE::Script>();
		if (auto* script = factory ? factory->Create() : nullptr) {
			script->SetCommand(a_command);
			script->CompileAndRun(Player());
			delete script;
		}
	}

	RE::TESBoundObject* Find(RE::FormID a_id, const char* a_plugin = "Skyrim.esm")
	{
		auto* form = RE::TESDataHandler::GetSingleton()->LookupForm(a_id, a_plugin);
		return form ? form->As<RE::TESBoundObject>() : nullptr;
	}

	void Give(RE::TESBoundObject* a_object, std::int32_t a_count = 1, bool a_notify = true)
	{
		if (a_object) {
			Run([a_object, a_count, a_notify] {
				Player()->AddObjectToContainer(a_object, nullptr, a_count, nullptr);
				if (a_notify) {
					RE::DebugNotification(std::format("{} +{}", a_object->GetName(), a_count).c_str());
				}
			});
		}
	}

	// ---- item lists, built once from whatever the load order contains ----

	struct Item
	{
		RE::TESBoundObject* object;
		std::string         name;
		std::string         effect;
	};

	std::vector<Item> g_weapons, g_armors, g_jewelry, g_potions;

	std::string Lower(std::string a_text)
	{
		for (auto& c : a_text) {
			c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
		}
		return a_text;
	}

	std::string EffectName(RE::EnchantmentItem* a_enchantment)
	{
		std::string name = a_enchantment->GetName();
		if (name.empty() && !a_enchantment->effects.empty() && a_enchantment->effects[0]->baseEffect) {
			name = a_enchantment->effects[0]->baseEffect->GetName();
		}
		return name;
	}

	template <class T>
	void Collect(T* a_form, std::vector<Item>& a_list)
	{
		if (a_form && a_form->formEnchanting && a_form->GetPlayable() && *a_form->GetName()) {
			a_list.push_back({ a_form, a_form->GetName(), EffectName(a_form->formEnchanting) });
		}
	}

	void BuildLists()
	{
		auto* data = RE::TESDataHandler::GetSingleton();
		for (auto* weapon : data->GetFormArray<RE::TESObjectWEAP>()) {
			Collect(weapon, g_weapons);
		}
		using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
		for (auto* armor : data->GetFormArray<RE::TESObjectARMO>()) {
			if (armor) {
				const bool jewelry = armor->HasPartOf(Slot::kRing) || armor->HasPartOf(Slot::kAmulet);
				Collect(armor, jewelry ? g_jewelry : g_armors);
			}
		}
		for (auto* potion : data->GetFormArray<RE::AlchemyItem>()) {
			if (potion && !potion->IsFood() && potion->GetPlayable() && *potion->GetName()) {
				const bool hasEffect = !potion->effects.empty() && potion->effects[0]->baseEffect;
				g_potions.push_back({ potion, potion->GetName(), hasEffect ? potion->effects[0]->baseEffect->GetName() : "" });
			}
		}
		for (auto* list : { &g_weapons, &g_armors, &g_jewelry, &g_potions }) {
			std::ranges::sort(*list, {}, &Item::name);
		}
	}

	// ---- material packs ----

	void GiveKeyword(const char* a_keyword)
	{
		for (auto* misc : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectMISC>()) {
			if (misc && misc->HasKeywordString(a_keyword)) {
				Give(misc, 50, false);
			}
		}
	}

	void GiveSmithing()
	{
		GiveKeyword("VendorItemOreIngot");
		GiveKeyword("VendorItemAnimalHide");  // leather and strips
		// Dragon scales, dragon bone, daedra heart.
		for (const RE::FormID id : { 0x03ADA3, 0x03ADA4, 0x03AD5B }) {
			Give(Find(id), 50, false);
		}
	}

	void GiveSoulGems()
	{
		// Gems that come pre-filled with a grand soul (grand and black).
		for (auto* gem : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESSoulGem>()) {
			if (gem && gem->GetContainedSoul() == RE::SOUL_LEVEL::kGrand && gem->GetPlayable() && *gem->GetName()) {
				Give(gem, 50, false);
			}
		}
	}

	void GiveIngredients()
	{
		for (auto* ingredient : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::IngredientItem>()) {
			if (ingredient && ingredient->GetPlayable() && *ingredient->GetName()) {
				Give(ingredient, 50, false);
			}
		}
	}

	void GiveSupplies()
	{
		Give(Find(0x00000A), 50, false);   // lockpick
		Give(Find(0x0139C0), 200, false);  // Daedric arrow
		// Ultimate healing potion; magicka and stamina are covered by god mode.
		Give(Find(0x039BE5), 50, false);
	}

	void Pack(void (*a_give)(), const char* a_name)
	{
		Run(a_give);
		Run([a_name] { RE::DebugNotification(std::format("{} masuk", a_name).c_str()); });
	}

	// ---- fixed "legend" picks (not all of them are enchanted) ----

	struct Loot
	{
		const char*             name;
		std::vector<RE::FormID> ids;
		const char*             plugin = "Skyrim.esm";
	};

	const std::vector<Loot> kWeapons{
		{ "Dawnbreaker", { 0x04E4EE } },
		{ "Daedric Bow", { 0x0139B5 } },
		{ "Mehrunes Razor", { 0x0240D2 } },
		{ "Chillrend", { 0x0F8318 } },
		{ "Volendrung", { 0x02ACD2 } },
		{ "Auriel's Bow", { 0x000800 }, "Dawnguard.esm" },
	};

	// Each set: body, boots, gauntlets, helmet/hood.
	const std::vector<Loot> kArmors{
		{ "Daedric", { 0x01396B, 0x01396A, 0x01396C, 0x01396D } },
		{ "Dragonplate", { 0x013966, 0x013965, 0x013967, 0x013969 } },
		{ "Dragonscale", { 0x01393E, 0x01393D, 0x01393F, 0x013940 } },
		{ "Nightingale", { 0x0FCC0F, 0x0FCC0D, 0x0FCC11, 0x0FCC12 } },
	};

	// ---- drawing ----

	void LootButtons(const std::vector<Loot>& a_loot)
	{
		ui::TextUnformatted("Legend:");
		for (const auto& loot : a_loot) {
			ui::SameLine();
			if (ui::Button(loot.name)) {
				for (const auto id : loot.ids) {
					Give(Find(id, loot.plugin));
				}
			}
		}
		ui::Separator();
	}

	void ItemTable(const std::vector<Item>& a_items, char (&a_search)[64], int a_count = 1)
	{
		ui::InputTextWithHint("##cari", "Cari nama atau efek...", a_search, sizeof(a_search));
		const auto needle = Lower(a_search);
		const auto flags = ui::ImGuiTableFlags_RowBg | ui::ImGuiTableFlags_ScrollY;
		if (!ui::BeginTable("items", 3, flags)) {
			return;
		}
		ui::TableSetupColumn("Nama", ui::ImGuiTableColumnFlags_WidthStretch);
		ui::TableSetupColumn("Efek", ui::ImGuiTableColumnFlags_WidthStretch);
		ui::TableSetupColumn("", ui::ImGuiTableColumnFlags_WidthFixed, 60.0f);
		for (std::size_t i = 0; i < a_items.size(); ++i) {
			const auto& item = a_items[i];
			if (!needle.empty() && Lower(item.name + " " + item.effect).find(needle) == std::string::npos) {
				continue;
			}
			ui::PushID(static_cast<int>(i));
			ui::TableNextRow();
			ui::TableNextColumn();
			ui::TextUnformatted(item.name.c_str());
			ui::TableNextColumn();
			ui::TextUnformatted(item.effect.c_str());
			ui::TableNextColumn();
			if (ui::Button(std::format("+{}", a_count).c_str())) {
				Give(item.object, a_count);
			}
			ui::PopID();
		}
		ui::EndTable();
	}

	void PlayerTab()
	{
		bool god = RE::PlayerCharacter::IsGodMode();
		if (ui::Checkbox("Kebal", &god)) {
			Run([] { Console("tgm"); });
		}
		float speed = Value(RE::ActorValue::kSpeedMult);
		if (ui::SliderFloat("Speed", &speed, 50.0f, 300.0f, "%.0f%%")) {
			Run([speed] { SetSpeed(speed); });
		}
		if (ui::Button("Reset speed")) {
			Run([] { SetSpeed(100.0f); });
		}
		ui::Separator();
		ui::TextUnformatted(std::format("Carry weight: {:.0f}", Value(RE::ActorValue::kCarryWeight)).c_str());
		if (ui::Button("Carry weight +1000")) {
			Run([] { AddCarryWeight(1000.0f); });
		}
	}

	void MaterialsTab()
	{
		ui::TextUnformatted("Sekali klik, masing-masing +50");
		if (ui::Button("Smithing")) Pack(GiveSmithing, "Bahan smithing");
		if (ui::Button("Soul gem terisi")) Pack(GiveSoulGems, "Soul gem");
		if (ui::Button("Semua bahan alchemy")) Pack(GiveIngredients, "Bahan alchemy");
		if (ui::Button("Bekal (lockpick, panah x200, potion)")) Pack(GiveSupplies, "Bekal");
	}

	void GoldTab()
	{
		const auto merchant = g_merchant.get();
		auto* gold = Find(0x00000F);
		const auto buttons = [gold](RE::ObjectRefHandle a_target) {
			for (const int amount : { 1000, 10000, 100000 }) {
				if (ui::Button(std::format("+{}", amount).c_str()) && gold) {
					Run([gold, amount, a_target] {
						if (const auto ref = a_target.get()) {
							ref->AddObjectToContainer(gold, nullptr, amount, nullptr);
						}
					});
				}
				ui::SameLine();
			}
			ui::TextUnformatted("");
		};

		ui::TextUnformatted("Gold kamu");
		ui::PushID("self");
		buttons(Player()->GetHandle());
		ui::PopID();
		ui::Separator();
		if (merchant && merchant->Is(RE::FormType::ActorCharacter)) {
			ui::TextUnformatted(std::format("Gold merchant: {}", merchant->GetName()).c_str());
			ui::PushID("merchant");
			buttons(g_merchant);
			ui::PopID();
		} else {
			ui::TextUnformatted("Gold merchant: arahkan crosshair ke pedagang, baru buka menu.");
		}
	}

	void Tab(const char* a_label, auto&& a_draw)
	{
		if (ui::BeginTabItem(a_label)) {
			a_draw();
			ui::EndTabItem();
		}
	}

	void __stdcall Render()
	{
		static char weaponSearch[64]{}, armorSearch[64]{}, jewelrySearch[64]{}, potionSearch[64]{};

		ui::PushStyleColor(ui::ImGuiCol_WindowBg, ui::ImVec4{ 0.07f, 0.07f, 0.08f, 0.96f });
		ui::PushStyleColor(ui::ImGuiCol_Button, ui::ImVec4{ 0.16f, 0.36f, 0.40f, 1.0f });
		const auto* screen = ui::GetMainViewport();
		ui::SetNextWindowPos(ui::ImVec2{ screen->Size.x * 0.2f, screen->Size.y * 0.15f }, ui::ImGuiCond_Appearing);
		ui::SetNextWindowSize(ui::ImVec2{ screen->Size.x * 0.6f, screen->Size.y * 0.7f }, ui::ImGuiCond_Appearing);

		bool open = true;
		if (ui::Begin("SKConsole", &open) && ui::BeginTabBar("tabs")) {
			Tab("Player", PlayerTab);
			Tab("Senjata", [] { LootButtons(kWeapons); ItemTable(g_weapons, weaponSearch); });
			Tab("Armor", [] { LootButtons(kArmors); ItemTable(g_armors, armorSearch); });
			Tab("Perhiasan", [] { ItemTable(g_jewelry, jewelrySearch); });
			Tab("Potion", [] { ItemTable(g_potions, potionSearch, 10); });
			Tab("Bahan", MaterialsTab);
			Tab("Gold", GoldTab);
			ui::EndTabBar();
		}
		ui::End();
		ui::PopStyleColor(2);
		if (!open) {
			g_window->IsOpen = false;
		}
	}

	// Right Shift toggles the window; Esc closes it. Returning true swallows the key.
	bool __stdcall OnInput(RE::InputEvent* a_event)
	{
		const auto* button = a_event ? a_event->AsButtonEvent() : nullptr;
		if (!button || button->GetDevice() != RE::INPUT_DEVICE::kKeyboard || !button->IsDown()) {
			return false;
		}
		const auto key = button->GetIDCode();
		if (g_window->IsOpen && (key == RE::BSKeyboardDevice::Keys::kRightShift || key == RE::BSKeyboardDevice::Keys::kEscape)) {
			g_window->IsOpen = false;
			return true;
		}
		// Paused means a menu, console or the title screen is already open.
		if (key == RE::BSKeyboardDevice::Keys::kRightShift && !RE::UI::GetSingleton()->GameIsPaused()) {
			g_merchant = g_crosshair;
			g_window->IsOpen = true;
			return true;
		}
		return false;
	}

	class Crosshair : public RE::BSTEventSink<SKSE::CrosshairRefEvent>
	{
		RE::BSEventNotifyControl ProcessEvent(const SKSE::CrosshairRefEvent* a_event, RE::BSTEventSource<SKSE::CrosshairRefEvent>*) override
		{
			g_crosshair = a_event && a_event->crosshairRef ? a_event->crosshairRef->GetHandle() : RE::ObjectRefHandle{};
			return RE::BSEventNotifyControl::kContinue;
		}
	};

	void OnMessage(SKSE::MessagingInterface::Message* a_message)
	{
		// PostLoad: every plugin DLL, including the framework, is loaded by now.
		if (a_message->type == SKSE::MessagingInterface::kPostLoad) {
			g_window = SKSEMenuFramework::AddWindow(Render, true);
			if (g_window) {
				SKSEMenuFramework::AddInputEvent(OnInput);
			}
		} else if (a_message->type == SKSE::MessagingInterface::kDataLoaded) {
			if (!g_window) {
				RE::DebugMessageBox("SKConsole butuh mod SKSE Menu Framework.");
				return;
			}
			BuildLists();
			static Crosshair crosshair;
			SKSE::GetCrosshairRefEventSource()->AddEventSink(&crosshair);
		}
	}
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
	SKSE::Init(a_skse);
	return SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
}
