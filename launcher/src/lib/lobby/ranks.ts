/** Tekken 7 ranks, as the game and the server count them (x2-utf8fix.c section 12, lobby/server/rank.js). */
export const RANK_NAMES = ["Beginner", "9th kyu", "8th kyu", "7th kyu", "6th kyu", "5th kyu", "4th kyu", "3rd kyu", "2nd kyu", "1st kyu",
  "1st dan", "2nd dan", "3rd dan", "Initiate", "Mentor", "Expert", "Grand Master", "Brawler", "Marauder", "Fighter", "Vanguard",
  "Warrior", "Vindicator", "Juggernaut", "Usurper", "Vanquisher", "Destroyer", "Savior", "Overlord", "Genbu", "Byakko", "Seiryu", "Suzaku",
  "Mighty Ruler", "Revered Ruler", "Divine Ruler", "Eternal Ruler", "Fujin", "Raijin", "Yaksa", "Ryujin", "Emperor", "Tekken King",
  "Tekken God", "True Tekken God", "Tekken God Prime"];
export const rankNeed = (r: number) =>
  r === 0 ? 100 : r <= 9 ? 200 : r <= 12 ? 300 : r <= 16 ? 450 : r <= 20 ? 600 : r <= 24 ? 750 : r <= 28 ? 900 : r <= 32 ? 1050 : r <= 36 ? 1200 : r <= 40 ? 1350 : 1500;
const ord = (k: number) => (k % 100 >= 11 && k % 100 <= 13 ? "th" : k % 10 === 1 ? "st" : k % 10 === 2 ? "nd" : k % 10 === 3 ? "rd" : "th");
/** "3rd kyu", "5th Dan": the level under the rank's name */
export const rankLevel = (r: number) => (r <= 0 ? "Beginner" : r <= 9 ? `${10 - r}${ord(10 - r)} kyu` : `${r - 9}${ord(r - 9)} Dan`);
