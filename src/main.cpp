// SKConsole: Right Shift opens an in-game popup with god mode, walk speed, weapons and armor.
#include <RE/Skyrim.h>
#include <SKSE/SKSE.h>

#include <algorithm>
#include <format>
#include <functional>
#include <string>
#include <vector>

namespace
{
	void OpenMenu();

	float Speed()
	{
		return RE::PlayerCharacter::GetSingleton()->AsActorValueOwner()->GetActorValue(RE::ActorValue::kSpeedMult);
	}

	void SetSpeed(float a_value)
	{
		auto* av = RE::PlayerCharacter::GetSingleton()->AsActorValueOwner();
		av->SetActorValue(RE::ActorValue::kSpeedMult, std::clamp(a_value, 50.0f, 300.0f));
		// The game only re-reads SpeedMult after carry weight changes.
		av->ModActorValue(RE::ActorValue::kCarryWeight, 0.1f);
		av->ModActorValue(RE::ActorValue::kCarryWeight, -0.1f);
	}

	void Console(const char* a_command)
	{
		const auto factory = RE::IFormFactory::GetConcreteFormFactoryByType<RE::Script>();
		if (auto* script = factory ? factory->Create() : nullptr) {
			script->SetCommand(a_command);
			script->CompileAndRun(RE::PlayerCharacter::GetSingleton());
			delete script;
		}
	}

	// Form IDs (local to their plugin) from UESP; leveled items use the strongest version.
	struct Loot
	{
		const char*              name;
		std::vector<RE::FormID>  ids;
		const char*              plugin = "Skyrim.esm";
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

	void Give(const Loot& a_loot)
	{
		auto* data = RE::TESDataHandler::GetSingleton();
		auto* player = RE::PlayerCharacter::GetSingleton();
		std::size_t added = 0;
		for (const auto id : a_loot.ids) {
			auto* form = data->LookupForm(id, a_loot.plugin);
			if (auto* object = form ? form->As<RE::TESBoundObject>() : nullptr) {
				player->AddObjectToContainer(object, nullptr, 1, nullptr);
				++added;
			}
		}
		const auto note = std::format("{}: {}/{} item masuk", a_loot.name, added, a_loot.ids.size());
		RE::DebugNotification(note.c_str());
	}

	class OnButton : public RE::IMessageBoxCallback
	{
	public:
		explicit OnButton(std::function<void(std::size_t)> a_run) :
			_run(std::move(a_run)) {}

		void Run(Message a_button) override { _run(static_cast<std::size_t>(a_button)); }

	private:
		std::function<void(std::size_t)> _run;
	};

	void ShowBox(const std::string& a_text, const std::vector<const char*>& a_labels, std::function<void(std::size_t)> a_run)
	{
		auto* factory = RE::MessageDataFactoryManager::GetSingleton()->GetCreator<RE::MessageBoxData>(
			RE::InterfaceStrings::GetSingleton()->messageBoxData);
		auto* box = factory ? factory->Create() : nullptr;
		if (!box) {
			return;
		}
		box->bodyText = a_text.c_str();
		for (const auto* label : a_labels) {
			box->buttonText.push_back(label);
		}
		box->callback = RE::BSTSmartPointer<RE::IMessageBoxCallback>{ new OnButton(std::move(a_run)) };
		box->QueueMessage();
	}

	// Next box is opened from a task, after the current one is gone.
	void Later(std::function<void()> a_open)
	{
		SKSE::GetTaskInterface()->AddTask(std::move(a_open));
	}

	void OpenLoot(const char* a_title, const std::vector<Loot>& a_list)
	{
		std::vector<const char*> labels;
		for (const auto& loot : a_list) {
			labels.push_back(loot.name);
		}
		labels.push_back("Kembali");
		ShowBox(a_title, labels, [a_title, &a_list](std::size_t a_button) {
			if (a_button < a_list.size()) {
				Give(a_list[a_button]);
				Later([a_title, &a_list] { OpenLoot(a_title, a_list); });
			} else {
				Later(OpenMenu);
			}
		});
	}

	void OpenMenu()
	{
		const auto text = std::format("SKConsole\nKebal: {}\nSpeed: {:.0f}%",
			RE::PlayerCharacter::IsGodMode() ? "ON" : "OFF", Speed());
		ShowBox(text, { "Kebal", "Speed -25", "Speed +25", "Reset speed", "Senjata", "Armor", "Tutup" },
			[](std::size_t a_button) {
				switch (a_button) {
				case 0: Console("tgm"); break;
				case 1: SetSpeed(Speed() - 25.0f); break;
				case 2: SetSpeed(Speed() + 25.0f); break;
				case 3: SetSpeed(100.0f); break;
				case 4: Later([] { OpenLoot("Senjata", kWeapons); }); return;
				case 5: Later([] { OpenLoot("Armor", kArmors); }); return;
				default: return;  // close
				}
				// Reopen so the new values show.
				Later(OpenMenu);
			});
	}

	class Hotkey : public RE::BSTEventSink<RE::InputEvent*>
	{
		RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* a_events, RE::BSTEventSource<RE::InputEvent*>*) override
		{
			for (auto* event = a_events ? *a_events : nullptr; event; event = event->next) {
				const auto* button = event->AsButtonEvent();
				if (button && button->GetDevice() == RE::INPUT_DEVICE::kKeyboard &&
					button->GetIDCode() == RE::BSKeyboardDevice::Keys::kRightShift && button->IsDown()) {
					// Paused means a menu, console or the title screen is already open.
					if (!RE::UI::GetSingleton()->GameIsPaused()) {
						SKSE::GetTaskInterface()->AddTask(OpenMenu);
					}
				}
			}
			return RE::BSEventNotifyControl::kContinue;
		}
	};
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
	SKSE::Init(a_skse);
	return SKSE::GetMessagingInterface()->RegisterListener([](SKSE::MessagingInterface::Message* a_message) {
		if (a_message->type == SKSE::MessagingInterface::kInputLoaded) {
			static Hotkey hotkey;
			RE::BSInputDeviceManager::GetSingleton()->AddEventSink(&hotkey);
		}
	});
}
