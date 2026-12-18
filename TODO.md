# Release preparation

- [ ] Decouple smoother pickup balls and A/B/X prompts from replacement texture-pack entries.
  Recognize the original textures supplied by the player's disc independently of PNG replacements,
  and expose a setting for the geometry enhancement. Preserve original lighting on the balls.
- [ ] Make the briefing text/shadow ordering correction work with the original font as well as a
  replacement. Keep opaque prompt labels in front and preserve the text/shadow depth separation.
- [ ] Verify packs disabled, no pack installed, partial packs and a complete pack. Original artwork
  must remain usable throughout; replacement artwork should be optional. Until decoupled, missing
  matching entries retain the original geometry and briefing behavior.
- [ ] Complete manual menu/navigation review, including Options, pause, A/B/X, Hall of Fame and the
  scrolled van/ramp/castle briefing. Review all four pickup colours and widescreen geometry in play.
- [ ] Prepare the source contribution and release notes, run the target-platform checks, and verify
  that the intended commits are included in the published release tag and downloads. A pushed
  branch is not a release. Keep HD artwork separate from the source release.
