#include "papyrus.h"

namespace Papyrus
{
	std::vector<int> GetVersion(STATIC_ARGS) {
		return { Plugin::VERSION[0], Plugin::VERSION[1], Plugin::VERSION[2] };
	}
	static void OpenContainer(RE::TESObjectREFR* a_ref, std::int32_t a_openType)
	{
		using func_t = void (*)(const RE::TESObjectREFR*, std::int32_t);
		static REL::Relocation<func_t> func{ RELOCATION_ID(50211, 51140) };
		func(a_ref, a_openType);
	}

	//0 is regular item transfer, 1 is stealing from a container or corpse, 2 is pickpocketing, 3 is transfer as teammate
	static bool OpenInventoryEx(STATIC_ARGS, RE::Actor* target, int type)
	{
		if (!target || target->IsDisabled()) return false;

		if (type < 0 || type > 3)
		{
			return false;
		}
		if (type == 2 && !target->CanPickpocket())
		{
			type = 3;
		}
		OpenContainer(target, type);
		return true;
	}

	static RE::TESForm* GetFormOwner(RE::TESObjectREFR* contRef, RE::TESForm* item)
	{
		if (!contRef || !item) return nullptr;

		if (item->IsGold() || item->IsLockpick()) { return nullptr; }

		auto* invChanges = contRef->GetInventoryChanges(true);
		if (invChanges && invChanges->entryList) {
			for (auto& entry : *invChanges->entryList) {
				if (entry && entry->object && entry->object->formID == item->formID)
				{
				//	logger::info("GetFormActorOwner() - Found invChange entry for item!"sv);
					return entry->GetOwner();
				}
			}
		}

		return nullptr;
	}

	static RE::TESNPC* GetFormActorOwner(STATIC_ARGS, RE::TESObjectREFR* contRef, RE::TESForm* item)
	{
		if (!contRef || !item) {
			a_vm->TraceStack("GetFormFactionOwner passed with at least 1 NONE argument.",
				a_stackID, RE::BSScript::IVirtualMachine::Severity::kWarning);
			return nullptr;
		}
		auto* ownerForm = GetFormOwner(contRef, item);
		return ownerForm->As<RE::TESNPC>();
	}

	
	static RE::TESFaction* GetFormFactionOwner(STATIC_ARGS, RE::TESObjectREFR* contRef, RE::TESForm* item)
	{
		if (!contRef || !item) {
			a_vm->TraceStack("GetFormFactionOwner passed with at least 1 NONE argument.",
				a_stackID, RE::BSScript::IVirtualMachine::Severity::kWarning);
			return nullptr;
		}
		auto* ownerForm = GetFormOwner(contRef, item);
		return ownerForm->As<RE::TESFaction>();
	}

	static bool IsFormStolen(STATIC_ARGS, RE::TESObjectREFR* contRef, RE::TESForm* item)
	{
		if (!contRef || !item) {
			a_vm->TraceStack("IsFormStolen passed with at least 1 NONE argument.",
				a_stackID, RE::BSScript::IVirtualMachine::Severity::kWarning);
			return false;
		}

		if (item->IsGold() || item->IsLockpick()) { return false; }

		auto* ownerForm = GetFormOwner(contRef, item);
		if (!ownerForm)
		{
			return false;
		}

		auto* ownerActor = ownerForm->As<RE::TESNPC>();
		if (ownerActor && ownerActor->formID != RE::PlayerCharacter::GetSingleton()->GetActorBase()->formID)
			return true;

		auto* ownerFact = ownerForm->As<RE::TESFaction>();
		if (ownerFact && !RE::PlayerCharacter::GetSingleton()->IsInFaction(ownerFact))
			return true;

		return false;
	}

	static bool SetFormOwner(RE::TESObjectREFR* contRef, RE::TESForm* item, RE::TESForm* owner)
	{
		if (!contRef || !item || !owner) return false;
		auto* base = skyrim_cast<RE::TESBoundObject*>(item);
		if (!base) {
			return false;
		}

		auto* invChanges = contRef->GetInventoryChanges(true);
		if (!invChanges) {
			return false;
		}

		auto* invLists = invChanges->entryList;
		if (!invLists || invLists->empty()) {
			return false;
		}
		bool success = false;

		for (auto& entry : *invChanges->entryList) {
			auto* obj = entry ? entry->GetObject() : nullptr;
			if (obj != base) continue;

			auto* xLists = entry->extraLists;
			if (xLists && !xLists->empty()) {
				for (auto* xList : *xLists) {
					auto extraOwnership = xList ? xList->GetByType<RE::ExtraOwnership>() : nullptr;
					if (extraOwnership) {
						xList->SetOwner(owner);
						success = true;
					}
				}
			}
		}

		return success; 
	}

	static bool SetFormActorOwner(STATIC_ARGS, RE::TESObjectREFR* contRef, RE::TESForm* item, RE::TESNPC* owner)
	{
		if (!contRef || !item || !owner) {
			a_vm->TraceStack("SetFormActorOwner passed with at least 1 NONE argument.",
				a_stackID, RE::BSScript::IVirtualMachine::Severity::kWarning);
			return false;
		}
		return SetFormOwner(contRef, item, owner);
	}

	static bool SetFormFactionOwner(STATIC_ARGS, RE::TESObjectREFR* contRef, RE::TESForm* item, RE::TESFaction* owner)
	{
		if (!contRef || !item || !owner) {
			a_vm->TraceStack("SetFormFactionOwner passed with at least 1 NONE argument.",
				a_stackID, RE::BSScript::IVirtualMachine::Severity::kWarning);
			return false;
		}
		return SetFormOwner(contRef, item, owner);
	}

	static int GetTotalGoldValue(STATIC_ARGS, RE::TESForm* item)
	{
		if (!item) {
			a_vm->TraceStack("GetTotalGoldValue passed with NONE item.",
				a_stackID, RE::BSScript::IVirtualMachine::Severity::kWarning);
		}
		auto* magicItem = item->As<RE::MagicItem>();
		if (magicItem) {
			float val = floor(magicItem->CalculateTotalGoldValue(RE::PlayerCharacter::GetSingleton()));
			return val < std::numeric_limits<int>::max() ?
				val > std::numeric_limits<int>::lowest() ? static_cast<int>(val) : std::numeric_limits<int>::lowest() :
				std::numeric_limits<int>::max();

		}
		return item ? item->GetGoldValue() : 0;
	}

	static RE::EnchantmentItem* GetFormEnchantmentInternal(RE::TESObjectREFR* contRef, RE::TESForm* item)
	{
		if (!contRef || !item) return nullptr;
		auto* base = skyrim_cast<RE::TESBoundObject*>(item);
		if (!base) {
			return nullptr;
		}

		if (!contRef->GetInventoryCounts().contains(base)) {
			return nullptr;
		}

		//Non-player made enchantment
		auto ench = base->As<RE::TESEnchantableForm>();
		if (ench && ench->formEnchanting) {
			return ench->formEnchanting;
		}

		auto* invChanges = contRef->GetInventoryChanges(true);
		if (!invChanges) {
			return nullptr;
		}

		auto* invLists = invChanges->entryList;
		if (!invLists || invLists->empty()) {
			return nullptr;
		}

		for (auto& entry : *invChanges->entryList) {
			auto* obj = entry ? entry->GetObject() : nullptr;
			if (obj != base) continue;

			auto* xLists = entry->extraLists;
			if (xLists && !xLists->empty()) {

				//Player-made enchantment
				for (auto* xList : *xLists) {
					auto xEnch = xList ? xList->GetByType<RE::ExtraEnchantment>() : nullptr;
					if (xEnch && xEnch->enchantment) {
						return xEnch->enchantment;
					}
				}
			}
		}

		return nullptr;
	}

	static RE::EnchantmentItem* GetFormEnchantment(STATIC_ARGS, RE::TESObjectREFR* contRef, RE::TESForm* item)
	{
		return GetFormEnchantmentInternal(contRef, item);
	}

	static int GetNumEnchantedFormsWithKeyword(STATIC_ARGS, RE::TESObjectREFR* contRef, RE::BGSKeyword* a_keyword)
	{
		if (!contRef || !a_keyword) return 0;
		int count = 0;
		//logger::info("  >GetNumEnchantedFormsWithKeyword() - keyword EDID = {}"sv, keywordEDID);

		auto* invChanges = contRef->GetInventoryChanges(true);
		if (!invChanges) {
			return 0;
		}

		auto* invLists = invChanges->entryList;
		if (!invLists || invLists->empty()) {
			return 0;
		}

		for (auto& entry : *invChanges->entryList) {
			auto* obj = entry ? entry->GetObject() : nullptr;
			if (!obj) {
				continue;
			}

			//Non-player made enchantment
			auto ench = obj->As<RE::TESEnchantableForm>();
			if (ench && ench->formEnchanting) {
				for (auto& effect : ench->formEnchanting->effects) {
					if (effect->baseEffect->HasKeyword(a_keyword)) {
						count += 1;
						break;
					}
				}
				continue;
			}

			auto* xLists = entry->extraLists;
			if (!xLists) {
				continue;
			}

			//Player-made enchantment
			for (auto* xList : *xLists) {
				auto xEnch = xList->GetByType<RE::ExtraEnchantment>();
				if (xEnch && xEnch->enchantment) {
					for (auto& effect : xEnch->enchantment->effects) {
						if (effect->baseEffect->HasKeyword(a_keyword)) {
							count += 1;
							break;
						}
					}
				}
			}
		}

		return count;
	}

	static float GetWeaponEnchantmentCost(STATIC_ARGS, RE::TESObjectREFR* contRef, RE::Actor* wielder, RE::TESForm* item)
	{
		if (!wielder) return 0;

		if (!item->Is(RE::FormType::Weapon)) {
			//logger::info("  >GetWeaponEnchantmentCost() ERROR item is not a weapon, aborted."sv);
			return 0;
		}

		auto* ench = GetFormEnchantmentInternal(contRef, item);
		if (!ench) {
			//logger::info("  >GetWeaponEnchantmentCost() WARNING no enchantment found, aborted."sv);
			return 0;
		}

		float val = ench->CalculateMagickaCost(wielder);
		return val;
	}

	static std::string_view GetFormDisplayName(STATIC_ARGS, RE::TESObjectREFR* contRef, RE::TESForm* item)
	{
		if (!contRef || !item) return "";
		auto* base = skyrim_cast<RE::TESBoundObject*>(item);
		if (!base) {
			return "";
		}

		if (!contRef->GetInventoryCounts().contains(base)) {
			return "";
		}

		auto* invChanges = contRef->GetInventoryChanges(true);
		if (!invChanges) {
			return "";
		}

		auto* invLists = invChanges->entryList;
		if (!invLists || invLists->empty()) {
			return "";
		}

		for (auto& entry : *invChanges->entryList) {
			auto* obj = entry ? entry->GetObject() : nullptr;
			if (obj != base) continue;

			auto* xLists = entry->extraLists;
			if (xLists && !xLists->empty()) {
				//Custom player-added name
				for (auto* xList : *xLists) {
					auto xTextData = xList ? xList->GetByType<RE::ExtraTextDisplayData>() : nullptr;
					if (xTextData && xTextData->displayName != "") {
						return xTextData->displayName;
					}
				}
			}
		}

		//Default base item name
		return item->GetName();
	}

	/*
	static bool SetFormDisplayName(STATIC_ARGS, RE::TESObjectREFR* contRef, RE::TESForm* item, std::string name, bool a_force)
	{
		bool renamed = false;

		if (!contRef || !item) return renamed;
		auto* base = skyrim_cast<RE::TESBoundObject*>(item);
		if (!base) {
			return renamed;
		}

		if (!contRef->GetInventoryCounts().contains(base)) {
			return renamed;
		}

		auto* invChanges = contRef->GetInventoryChanges(true);
		if (!invChanges) {
			return renamed;
		}

		auto* invLists = invChanges->entryList;
		if (!invLists || invLists->empty()) {
			return renamed;
		}

		for (auto& entry : *invChanges->entryList) {
			auto* obj = entry ? entry->GetObject() : nullptr;
			if (obj != base) continue;

			auto* xLists = entry->extraLists;
			if (xLists && !xLists->empty()) {
				for (auto* xList : *xLists) {
					auto xTextData = xList ? xList->GetByType<RE::ExtraTextDisplayData>() : nullptr;
					if (xTextData) {
						bool inUse = xTextData->displayNameText || xTextData->ownerQuest;
						if (inUse && a_force) {
							xTextData->displayNameText = nullptr;
							xTextData->ownerQuest = nullptr;
						}
						renamed = !inUse || a_force;
						xTextData->SetName(name.c_str());
						return renamed;
					}
				}

				auto xTextData = new RE::ExtraTextDisplayData(name.c_str());
				xLists->front()->Add(xTextData);
				renamed = true;
				return renamed;
			}
		}

		
	}
	*/

	static RE::TESObjectREFR* GetCurrentCrosshairRef(STATIC_ARGS)
	{
		auto* crosshair_data = RE::CrosshairPickData::GetSingleton();
		if (!crosshair_data) {
			return nullptr;
		}

		// CommonLibSSE-NG keeps one handle per VR device (flat runtimes only use slot 0).
		// GetActiveTarget() picks the right slot; mirror its order for targetActor.
		if (auto target = crosshair_data->GetActiveTarget(); target) {
			return target.get().get();
		}

		if (REL::Module::IsVR()) {
			for (const auto& handle : crosshair_data->targetActor) {
				if (handle) {
					return handle.get().get();
				}
			}
			return nullptr;
		}

		const auto& targetActor = crosshair_data->targetActor[0];
		return targetActor ? targetActor.get().get() : nullptr;
	}


	//check if current actor's base form is a FF form, if not then great you can just spawn copy, 
		//if it is a FF form then get faceNPC field, if that is not a FF form and not null then great you can spawn a copy of that

		//on your temporary actor (RE::Actor*) (that has the temporary actor base form RE::TESNPC*), get faceNPC field, 
		// then see if that faceNPC (this is also a RE::TESNPC*) is temporary or not, if it's not temporary it should be possible to create your new shadow clone actor from this


	static RE::TESNPC* GetLeveledActorBaseSafe(STATIC_ARGS, RE::Actor* target)
	{
		if (!target)
		{
			a_vm->TraceStack("GetLeveledActorBaseSafe passed with a NONE argument.",
				a_stackID, RE::BSScript::IVirtualMachine::Severity::kWarning);
			return nullptr;
		}

		//Same form Papyrus Actor.GetLeveledActorBase() returns
		auto* lvlActorBase = target->GetActorBase();
		if (lvlActorBase && !lvlActorBase->IsDynamicForm())
		{
			logger::info("  > GetLeveledActorBaseSafe() - Leveled actor base is not temporary, so we can use it"sv);
			return lvlActorBase;
		}

		//Engine sets faceNPC to the NPC the temp base copied its traits/face from
		auto* faceNPC = lvlActorBase ? lvlActorBase->faceNPC : nullptr;
		if (faceNPC && !faceNPC->IsDynamicForm())
		{
			logger::info("  > GetLeveledActorBaseSafe() - faceNPC is not temporary, so we can use it"sv);
			return faceNPC;
		}

		//Same form Papyrus Actor.GetActorBase() returns for leveled actors
		auto* xLvl = target->extraList.GetByType<RE::ExtraLeveledCreature>();
		auto* origBase = xLvl && xLvl->originalBase ? xLvl->originalBase->As<RE::TESNPC>() : nullptr;
		if (origBase && !origBase->IsDynamicForm())
		{
			logger::info("  > GetLeveledActorBaseSafe() - falling back to the original leveled base"sv);
			return origBase;
		}

		return nullptr;
	}

	//----------------------------------------------------------------------------------------------------
	//EquipState:
	//0 = All
	//1 = Only equipped
	//2 = Not equipped
	static std::vector<RE::TESForm*> GetAllItemsOfType(STATIC_ARGS, RE::TESObjectREFR* contRef, std::uint32_t formTypeIndex, std::uint32_t equipState = 0, bool noFavorited = true, bool noQuestItems = true)
	{
		if (!contRef) return {};

		auto* invChanges = contRef->GetInventoryChanges(true);
		if (!invChanges) { return {};}

		auto* invLists = invChanges->entryList;
		if (!invLists || invLists->empty()) { return {}; }

		const auto formType = static_cast<RE::FormType>(formTypeIndex);
		auto itemList = std::vector<RE::TESForm*>{};

		for (const auto& entry : *invLists) {
			const auto obj = entry ? entry->object : nullptr;
			if (!obj) { continue; }

			const auto item = obj->As<RE::TESForm>();
			if (!item) { continue; }

			if (formType != RE::FormType::None && item->Is(formType) == false) { continue; }

			if (noFavorited && entry->IsFavorited()) { continue; }
			if (noQuestItems && entry->IsQuestObject()) { continue; }
			if (equipState == 1 && !entry->IsWorn()) { continue; }
			if (equipState == 2 && entry->IsWorn()) { continue; }

			itemList.push_back(item);
		}

		return itemList;
	}

	static void Bind(VM& a_vm) {
		logger::info("  >Binding OpenInventoryEx..."sv);
		BIND(OpenInventoryEx);
		logger::info("  >Binding GetFormActorOwner..."sv);
		BIND(GetFormActorOwner);
		logger::info("  >Binding GetFormFactionOwner..."sv);
		BIND(GetFormFactionOwner);
		logger::info("  >Binding SetFormActorOwner..."sv);
		BIND(SetFormActorOwner);
		logger::info("  >Binding SetFormFactionOwner..."sv);
		BIND(SetFormFactionOwner);
		logger::info("  >Binding IsFormStolen..."sv);
		BIND(IsFormStolen);
		logger::info("  >Binding GetTotalGoldValue..."sv);
		BIND(GetTotalGoldValue);
		logger::info("  >Binding GetFormEnchantment..."sv);
		BIND(GetFormEnchantment);
		logger::info("  >Binding GetWeaponEnchantmentCost..."sv);
		BIND(GetWeaponEnchantmentCost);
		logger::info("  >Binding GetNumEnchantedFormsWithKeyword..."sv);
		BIND(GetNumEnchantedFormsWithKeyword);
		logger::info("  >Binding GetFormDisplayName..."sv);
		BIND(GetFormDisplayName);
		logger::info("  >Binding GetCurrentCrosshairRef..."sv);
		BIND(GetCurrentCrosshairRef);
		logger::info("  >Binding GetLeveledActorBaseSafe..."sv);
		BIND(GetLeveledActorBaseSafe);
		logger::info("  >Binding GetAllItemsOfType..."sv);
		BIND(GetAllItemsOfType);
	}

	bool RegisterFunctions(VM* a_vm) {
		SECTION_SEPARATOR;
		logger::info("Binding papyrus functions in SteelfeathersPapyrusExtensions..."sv, script);
		Bind(*a_vm);
		logger::info("Finished binding functions."sv);
		return true;
	}
}
