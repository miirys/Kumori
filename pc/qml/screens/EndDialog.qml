import Kumori

Confirm {
    property string game
    question: "End " + game + "?"
    about: "Unsaved progress will be lost."
    yes: "End Game"
}
