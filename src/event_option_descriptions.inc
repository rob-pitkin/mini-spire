// The event options' buttons (run-tui.md §9.6, Q25): {option, label, what it
// does, what it says when greyed}. Labels are StS's button names; the text is
// the game's functional wording as each event's slaythespire.wiki.gg page
// quotes it, and never its narrative (Q6 (a)). Where the numbers go is the
// decompiled class's (`OPTIONS[0] + this.damage + OPTIONS[1]`): "{}" is
// EventOptionView::amount then amount2, "{potion}" and "{card}" are
// EventView's offers. A fixed number is written out, and
// EventOptionTextsStateTheEnginesConstants checks it against the engine's.
//
// Ours rather than the game's, because the game's says less than its button
// shows or does: Stomp ("Anger the Mushrooms"), Trade ("50%: Good Face. 50%:
// Bad Face."), Rummage (the wiki's "a special relic"; the button previews
// Warped Tongs), and every locked text but Destroy's, which neither source
// quotes. Rows in EventOption order; event_option_label() and the two after
// it look them up by id.

// Act 1 events.
{EventOption::BigFishBanana, "Banana", "Heal {} HP.", ""},
{EventOption::BigFishDonut, "Donut", "Max HP +5.", ""},
{EventOption::BigFishBox, "Box", "Obtain a Relic. Become Cursed - Regret.", ""},
{EventOption::ClericHeal, "Heal", "35 Gold: Heal {} HP.", "Requires: 35 Gold."},
{EventOption::ClericPurify, "Purify", "50 Gold: Remove a card from your deck.",
 "Requires: 50 Gold."},
{EventOption::ClericLeave, "Leave", "Nothing happens.", ""},
{EventOption::DeadAdventurerSearch, "Search",
 "Find loot. {}% chance the elite returns and you fight it.", ""},
{EventOption::DeadAdventurerLeave, "Leave", "Nothing happens.", ""},
{EventOption::GoldenIdolTake, "Take", "Obtain Golden Idol. Trigger a trap.",
 ""},
{EventOption::GoldenIdolLeave, "Leave", "Nothing happens.", ""},
{EventOption::GoldenIdolOutrun, "Outrun", "Become Cursed - Injury.", ""},
{EventOption::GoldenIdolSmash, "Smash", "Take {} damage.", ""},
{EventOption::GoldenIdolHide, "Hide", "Lose {} Max HP.", ""},
{EventOption::WingStatuePray, "Pray",
 "Remove a card from your deck. Lose 7 HP.", ""},
{EventOption::WingStatueDestroy, "Destroy", "Gain 50-80 Gold.",
 "Requires: a card with 10 or more damage."},
{EventOption::WingStatueLeave, "Leave", "Nothing happens.", ""},
{EventOption::GoopGather, "Gather Gold", "Gain 75 Gold. Lose 11 HP.", ""},
{EventOption::GoopLeave, "Leave It", "Lose {} Gold.", ""},
{EventOption::SsssserpentAgree, "Agree",
 "Gain 175 Gold. Become Cursed - Doubt.", ""},
{EventOption::SsssserpentDisagree, "Disagree", "Nothing happens.", ""},
{EventOption::LivingWallForget, "Forget", "Remove a card from your deck.", ""},
{EventOption::LivingWallChange, "Change", "Transform a card in your deck.", ""},
{EventOption::LivingWallGrow, "Grow", "Upgrade a card in your deck.",
 "Requires: a card that can be upgraded."},
{EventOption::MushroomsStomp, "Stomp",
 "Fight 3 Fungi Beasts. The rewards include Odd Mushroom.", ""},
{EventOption::MushroomsEat, "Eat", "Heal {} HP. Become Cursed - Parasite.", ""},
{EventOption::ScrapOozeReachIn, "Reach Inside",
 "Lose {} HP. {}% chance to find a Relic.", ""},
{EventOption::ScrapOozeLeave, "Leave", "Nothing happens.", ""},
{EventOption::ShiningLightEnter, "Enter", "Upgrade 2 random cards. Lose {} HP.",
 "Requires: a card that can be upgraded."},
{EventOption::ShiningLightLeave, "Leave", "Nothing happens.", ""},

// Shrines.
{EventOption::GoldenShrinePray, "Pray", "Gain 100 Gold.", ""},
{EventOption::GoldenShrineDesecrate, "Desecrate",
 "Gain 275 Gold. Become Cursed - Regret.", ""},
{EventOption::GoldenShrineLeave, "Leave", "Nothing happens.", ""},
{EventOption::TransmogrifierPray, "Pray", "Transform a card.", ""},
{EventOption::TransmogrifierLeave, "Leave", "Nothing happens.", ""},
{EventOption::PurifierPray, "Pray", "Remove a card from your deck.", ""},
{EventOption::PurifierLeave, "Leave", "Nothing happens.", ""},
{EventOption::UpgradeShrinePray, "Pray", "Upgrade a card.",
 "Requires: a card that can be upgraded."},
{EventOption::UpgradeShrineLeave, "Leave", "Nothing happens.", ""},

// One-time events.
{EventOption::OminousForgeForge, "Forge", "Upgrade a card in your deck.",
 "Requires: a card that can be upgraded."},
{EventOption::OminousForgeRummage, "Rummage",
 "Obtain Warped Tongs. Become Cursed - Pain.", ""},
{EventOption::OminousForgeLeave, "Leave", "Nothing happens.", ""},
{EventOption::FaceTraderTouch, "Touch", "Lose {} HP. Gain 75 Gold.", ""},
{EventOption::FaceTraderTrade, "Trade",
 "Obtain a random face relic you do not have.", ""},
{EventOption::FaceTraderLeave, "Leave", "Nothing happens.", ""},
{EventOption::DivineFountainDrink, "Drink", "Remove all Curses from your deck.",
 ""},
{EventOption::DivineFountainLeave, "Leave", "Nothing happens.", ""},
{EventOption::NoteForYourselfTakeAndGive, "Take and Give",
 "Obtain {card}. Store a card from your deck: it is removed.", ""},
{EventOption::NoteForYourselfIgnore, "Ignore", "Nothing happens.", ""},
{EventOption::WeMeetAgainGivePotion, "Give Potion",
 "Lose {potion}. Obtain a Relic.", "Requires: a potion."},
{EventOption::WeMeetAgainGiveGold, "Give Gold", "Lose {} Gold. Obtain a Relic.",
 "Requires: 50 Gold."},
{EventOption::WeMeetAgainGiveCard, "Give Card", "Lose {card}. Obtain a Relic.",
 "Requires: a card that is not a starter card or a curse."},
{EventOption::WeMeetAgainAttack, "Attack", "Nothing happens.", ""},
{EventOption::WomanInBlueBuyOne, "Buy 1 Potion",
 "20 Gold: Obtain 1 random Potion.", ""},
{EventOption::WomanInBlueBuyTwo, "Buy 2 Potions",
 "30 Gold: Obtain 2 random Potions.", ""},
{EventOption::WomanInBlueBuyThree, "Buy 3 Potions",
 "40 Gold: Obtain 3 random Potions.", ""},
{EventOption::WomanInBlueLeave, "Leave", "Nothing happens.", ""},
