// Neow's bonuses as their buttons read (run-tui.md §9.3, Q15): the game's
// functional wording (NeowReward's labels, as slaythespire.wiki.gg's Neow page
// quotes them), with "{}" where NeowOptionView::bonus_amount goes. Rows in
// NeowBonus order; neow_bonus_description() looks them up by id.
// Slot 0.
{NeowBonus::ThreeCards, "Choose a card to obtain."},
{NeowBonus::OneRandomRareCard, "Obtain a random Rare Card."},
{NeowBonus::RemoveCard, "Remove a card."},
{NeowBonus::UpgradeCard, "Upgrade a card."},
{NeowBonus::TransformCard, "Transform a card."},
{NeowBonus::RandomColorless, "Choose an Uncommon Colorless Card to obtain."},
// Slot 1.
{NeowBonus::ThreePotions, "Obtain 3 random Potions."},
{NeowBonus::RandomCommonRelic, "Obtain a random Common Relic."},
{NeowBonus::MaxHp, "Gain {} Max HP."},
{NeowBonus::NeowsLament, "Enemies in your next three combats will have 1 HP."},
{NeowBonus::HundredGold, "Gain 100 Gold."},
// Slot 2, after its drawback.
{NeowBonus::RareColorless, "Choose a Rare Colorless Card to obtain."},
{NeowBonus::RemoveTwo, "Remove 2 cards."},
{NeowBonus::RareRelic, "Obtain a random Rare Relic."},
{NeowBonus::ThreeRareCards, "Choose a Rare Card to obtain."},
{NeowBonus::TwoFiftyGold, "Gain 250 Gold."},
{NeowBonus::TransformTwo, "Transform 2 cards."},
{NeowBonus::LargeMaxHp, "Gain {} Max HP."},
// Slot 3.
{NeowBonus::BossRelic, "Replace your starter relic with a random Boss Relic."},
