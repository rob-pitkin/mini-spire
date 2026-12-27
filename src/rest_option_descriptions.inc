// What each campfire button does (run-tui.md §9.5, Q22), in our words after
// the game's functional text (Q6 (a)), checked against slaythespire.wiki.gg's
// Rest Sites page (2026-12-27). "{}" is RestOptionView::heal_amount on Rest and
// kGiryaMaxUses on Lift. Rows in RestOption order; rest_option_description()
// looks them up by id.
{RestOption::Rest, "Heal {} HP (30% of your Max HP)."},
{RestOption::Smith, "Upgrade a card in your deck."},
{RestOption::Lift, "Permanently gain 1 Strength (Girya, at most {} times)."},
{RestOption::Toke, "Remove a card from your deck (Peace Pipe)."},
{RestOption::Dig, "Obtain a random relic (Shovel)."},
