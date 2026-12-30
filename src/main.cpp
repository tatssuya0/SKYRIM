// SKConsole: Right Shift opens an in-game popup with god mode and walk speed.
#include <RE/Skyrim.h>
#include <SKSE/SKSE.h>

#include <algorithm>
#include <format>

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

	class OnButton : public RE::IMessageBoxCallback
	{
		void Run(Message a_button) override
		{
			switch (static_cast<int>(a_button)) {
			case 0: Console("tgm"); break;
			case 1: SetSpeed(Speed() - 25.0f); break;
			case 2: SetSpeed(Speed() + 25.0f); break;
			case 3: SetSpeed(100.0f); break;
			default: return;  // close
			}
			// Reopen after this box is gone so the new values show.
			SKSE::GetTaskInterface()->AddTask(OpenMenu);
		}
	};

	void OpenMenu()
	{
		auto* factory = RE::MessageDataFactoryManager::GetSingleton()->GetCreator<RE::MessageBoxData>(
			RE::InterfaceStrings::GetSingleton()->messageBoxData);
		auto* box = factory ? factory->Create() : nullptr;
		if (!box) {
			return;
		}
		const auto text = std::format("SKConsole\nKebal: {}\nSpeed: {:.0f}%",
			RE::PlayerCharacter::IsGodMode() ? "ON" : "OFF", Speed());
		box->bodyText = text.c_str();
		for (auto* label : { "Kebal", "Speed -25", "Speed +25", "Reset speed", "Tutup" }) {
			box->buttonText.push_back(label);
		}
		box->callback = RE::BSTSmartPointer<RE::IMessageBoxCallback>{ new OnButton };
		box->QueueMessage();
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
