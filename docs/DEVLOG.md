# Development Log

I am writing this log to keep track of my development progress and to document the changes I make to the project.
This will help me stay organized and provide a reference for future development.

## 03 November 2026 16:23:29

Today Ill make a simple algorithm to give best task to do:

1. If its an event(fixed start time to fix end,like maybe a test or exam) then it is what you'll do 
2. If its something like a gym session, a swimming class , so most probably you should do it at that time , but if you have smth of (type-1), then it gets less priority.
3. Normal deadlines will be prioritized by no. of days left, severity of it,and category of it(like career/side projects/ health). 
Also an exam is event but prep for it is another task, which is a deadline(basically with deadline=start time of exam).
4. If exams etc have too much time left then projects and other interests will be prioritized , and if a project gets too much time in dust it will resurface basically.
5. For big exams like end sem or mid sem..., when less than 7 days left all other things will dont have time for em; and for smaller things it will be say 2 days. 
6. Basic structure of it is as follows:-
    - Hard-fixed event has to be done always(Exam etc) - MAX_SCORE
    - Another task of prep for exams etc. will be like low at start , a linear increase to a point and will be at max before a window of time(2/7 etc days.)
    - Semi-fixed tasks will have slight less value than MAX_SCORE
    - For acads/proj/ideas ... have exponential rise... intially(proj>acad>ideas) .. finally(acads>proj>ideas)

* Variables : - `Category(acads/ projects/ chores/ health/ random ideas)`.
                `Type(event / deadline)`
                `Severity(more for exam less for test)`

---

##  04 December 2026 15:47:16

Continuing:-
Here ar the inputs i think we need for each type/category:
Fixed :- start , end time
Semifixed :- its just fixed but with less consequences
Repeating:- intereval; frequency
Deadline:- deadline
Chill:- nothing

Academic:- major / minor (it'll be fixed/deadline)
Projects:- major / minor (its mostly deadline/chill)
Health:-   nothing ig (its mostly repeating)
Chores:- maybe major/minor (repeating/deadline)
merging both health and chores into one (Life) health is ig more frequent repeating thing in life ig
Ideas:- its jus chill (basically minor minor project(im removing it with no deadline))

##  05 December 2026 19:07:11

Today i completed the base design for the scorer. Things to do next are:
- Changing score with Work count 
- Repeating tasks
- Changing other files accordingly

##  08 December 2026 23:06:11

Finished work count. did the following:
- For chill things just a simple roll back to few days
- for projects change p to be lesser aka 1- (1-p)*multiplier
- changed eff days left to be relaxed if work is being done
